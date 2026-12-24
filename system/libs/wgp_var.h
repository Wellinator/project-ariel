// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the user's WGP map record: its layout, its parser and the decision taken once
 * per boot before amdgpu loads (header only, pure logic: no I/O, no allocation, no libc call).
 * sdk/PROPOSAL-cu-map-boot.md, approved 2026-12-12 (1A, 2A, 3A), step 1; its amendment 1
 * (approved 2026-12-14, 1C) moved the record from an EFI variable to a file and the decision from
 * the kernel to user space. The names below still say "variable" for the 32-byte record.
 *
 * One header for both callers, so they cannot drift apart:
 *  - wgp-boot (os/init/wgp_boot.h, run by the bring-up right after the data step) reads the file
 *    system_data/priv/arielos/wgp-map, calls wgpv_decide() once, writes the record back when the
 *    decision needs it (durably, before the load), and then runs `modprobe amdgpu
 *    ariel_wgp_mask=...` (patch 0005 v4, the boot parameter). amdgpu is never unloaded, so the
 *    first init's masks are reused at every later hw_init (resume, reset): the map is decided once
 *    per boot (the proposal, "The map, decided once", with amendment 1's point 7);
 *  - the system's map code (step 3) changes the file only through the wgpv_op_* calls below,
 *    gated by the boot's reported source (/run/ariel/wgp-source, written by wgp-boot; a boot whose
 *    map was not applied reports not-applied and no gate runs).
 * The __KERNEL__ branch below is kept from 1A (no kernel caller since amendment 1).
 * test_wgp_var.c checks it on the host (the proposal's Checks 1 and 2), with eight controls;
 * system/test_wgp_boot.c checks wgp-boot around it.
 *
 * The record, layout v1: 32 bytes, little-endian, encoded and decoded byte by byte (no struct
 * cast, so the host's and the kernel's padding and byte order never matter):
 *    0 u32 magic 0x50475741 (the bytes "AWGP")   4 u16 version 1        6 u16 size 32
 *    8 u32 board_id (the hardware's: the CRC-32 below of DMI product_uuid, else board_serial,
 *          else eth0's MAC address, placeholders skipped; amendment 1, point 6; wgp_boot.h)
 *   12 u8 validated[4]   16 u8 pending[4]   20 u8 oneshot[4]
 *   24 u8 pending_state  25 u8 oneshot_state (0 none, 1 untried, 2 tried)
 *   26 u8 counter (boots of a non-fused validated map not yet confirmed at `ready`)
 *   27 u8 flags (bit 0: the validated map was demoted to the fused map after a failure)
 *   28 u32 CRC-32 of bytes 0..27
 * The four masks are SE0.SA0, SE0.SA1, SE1.SA0, SE1.SA1, bit w = WGP w, as patch 0005's
 * ariel_wgp_mask. validated all zero = the fused map (a factory board). The file holds exactly
 * these 32 bytes.
 *
 * The CRC is this file's own bitwise CRC-32 (IEEE 802.3, reflected, polynomial 0xEDB88320, initial
 * value and final XOR 0xFFFFFFFF; check value 0xCBF43926 for "123456789"), so the host and the
 * kernel compute it with the same code (no table, no crc32 library on either side).
 */
#ifndef ARIEL_WGP_VAR_H
#define ARIEL_WGP_VAR_H

#ifdef __KERNEL__
#include <linux/types.h>
typedef u8 wgpv_u8;
typedef u16 wgpv_u16;
typedef u32 wgpv_u32;
#else
#include <stdint.h>
typedef uint8_t wgpv_u8;
typedef uint16_t wgpv_u16;
typedef uint32_t wgpv_u32;
#endif

/* Controls (test_wgp_var.c, make check-wgp-var): each must make the test fail.
 * 1 a pending / one-shot map is never marked tried; 2 a validated map is never demoted at 3
 * unconfirmed boots; 3 wgpv_op_clear_counter ignores the boot's source; 4 the validity check skips
 * an SA whose mask is 0 (neither refused nor in the AND); 5 the CRC is not checked; 6
 * wgpv_op_end_oneshot ignores the boot's source and the entry's state; 7 dropping a tried pending /
 * one-shot entry does not count the validated boot; 8 a failed tried-write falls back to the
 * validated map, uncounted (7 and 8: the rollback before the review of 2026-12-12); 9
 * wgpv_op_restore_factory leaves the pending entry in place (step 3's restore factory); 10
 * wgpv_op_reject ignores the boot's source and the entry's state (step 3's check, point 4). */
#ifndef WGPV_MUTATION
#define WGPV_MUTATION 0
#endif

#define WGPV_MAGIC 0x50475741u /* "AWGP" in the variable's byte order */
#define WGPV_VERSION 1u
#define WGPV_SIZE 32u
#define WGPV_CRC_OFF 28u
#define WGPV_NUM_SA 4 /* 2 SE x 2 SA, patch 0005's ARIEL_CU_NUM_SA_ALL */
#define WGPV_MASK_MAX 0x1fu /* 5 WGPs per SA, patch 0005's ARIEL_WGP_MASK_MAX */
/* 2A: at this many unconfirmed boots the validated map is replaced by the fused map. */
#define WGPV_DEMOTE_AT 3u
#define WGPV_FLAG_DEMOTED 0x01u

/* pending_state / oneshot_state */
enum wgpv_state { WGPV_NONE = 0, WGPV_UNTRIED = 1, WGPV_TRIED = 2 };

/* What the boot decided: wgp-boot reports it in /run/ariel/wgp-source (amendment 1, point 4;
 * not-applied instead when the masks did not take); user space acts on the record only from it. */
enum wgpv_source {
	WGPV_SRC_CMDLINE = 0,
	WGPV_SRC_FUSED,
	WGPV_SRC_VALIDATED,
	WGPV_SRC_PENDING,
	WGPV_SRC_ONESHOT,
	WGPV_SRC_FALLBACK_VALIDATED,
	WGPV_SRC_FALLBACK_FUSED,
	WGPV_SRC_COUNT
};

static inline const char *wgpv_source_name(enum wgpv_source s)
{
	switch (s) {
	case WGPV_SRC_CMDLINE: return "cmdline";
	case WGPV_SRC_FUSED: return "fused";
	case WGPV_SRC_VALIDATED: return "validated";
	case WGPV_SRC_PENDING: return "pending";
	case WGPV_SRC_ONESHOT: return "oneshot";
	case WGPV_SRC_FALLBACK_VALIDATED: return "fallback-validated";
	case WGPV_SRC_FALLBACK_FUSED: return "fallback-fused";
	default: return "unknown";
	}
}

/* Whether the caller writes the masks to the registers. The fused sources write nothing: the chip
 * already runs its fused map at the first init (patch 0005: an empty parameter returns before any
 * register access); their masks are only reported. */
static inline int wgpv_source_writes_masks(enum wgpv_source s)
{
	return s == WGPV_SRC_CMDLINE || s == WGPV_SRC_VALIDATED || s == WGPV_SRC_PENDING ||
	       s == WGPV_SRC_ONESHOT || s == WGPV_SRC_FALLBACK_VALIDATED;
}

/* Why a variable was refused (0 = accepted). */
enum wgpv_err {
	WGPV_OK = 0,
	WGPV_E_LEN,       /* not exactly WGPV_SIZE bytes (short or oversize) */
	WGPV_E_MAGIC,
	WGPV_E_VERSION,
	WGPV_E_SIZE,      /* the size field is not WGPV_SIZE */
	WGPV_E_CRC,
	WGPV_E_STATE,     /* a state above WGPV_TRIED */
	WGPV_E_BOTH,      /* a pending map and a one-shot count both active (2A: never coexist) */
	WGPV_E_VALIDATED, /* a non-zero validated map that is not a valid mask set */
	WGPV_E_PENDING,   /* an active pending map that is not a valid mask set */
	WGPV_E_ONESHOT,   /* an active one-shot map that is not a valid mask set */
	WGPV_E_REFUSED    /* an operation refused (wgpv_op_*) */
};

static inline const char *wgpv_err_name(enum wgpv_err e)
{
	switch (e) {
	case WGPV_OK: return "ok";
	case WGPV_E_LEN: return "length";
	case WGPV_E_MAGIC: return "magic";
	case WGPV_E_VERSION: return "version";
	case WGPV_E_SIZE: return "size";
	case WGPV_E_CRC: return "crc";
	case WGPV_E_STATE: return "state";
	case WGPV_E_BOTH: return "pending-and-oneshot";
	case WGPV_E_VALIDATED: return "validated-masks";
	case WGPV_E_PENDING: return "pending-masks";
	case WGPV_E_ONESHOT: return "oneshot-masks";
	case WGPV_E_REFUSED: return "refused";
	default: return "unknown";
	}
}

/* The variable decoded. */
struct wgpv_var {
	wgpv_u32 board_id;
	wgpv_u8 validated[WGPV_NUM_SA];
	wgpv_u8 pending[WGPV_NUM_SA];
	wgpv_u8 oneshot[WGPV_NUM_SA];
	wgpv_u8 pending_state;
	wgpv_u8 oneshot_state;
	wgpv_u8 counter;
	wgpv_u8 flags;
};

/* CRC-32, IEEE 802.3 reflected, bit by bit (the header's comment). */
static inline wgpv_u32 wgpv_crc32(const wgpv_u8 *p, wgpv_u32 n)
{
	wgpv_u32 crc = 0xFFFFFFFFu, i;
	int b;

	for (i = 0; i < n; i++) {
		crc ^= p[i];
		for (b = 0; b < 8; b++)
			crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
	}
	return crc ^ 0xFFFFFFFFu;
}

static inline wgpv_u32 wgpv_get32(const wgpv_u8 *p)
{
	return (wgpv_u32)p[0] | ((wgpv_u32)p[1] << 8) | ((wgpv_u32)p[2] << 16) | ((wgpv_u32)p[3] << 24);
}

static inline wgpv_u16 wgpv_get16(const wgpv_u8 *p)
{
	return (wgpv_u16)((wgpv_u16)p[0] | ((wgpv_u16)p[1] << 8));
}

static inline void wgpv_put32(wgpv_u8 *p, wgpv_u32 v)
{
	p[0] = (wgpv_u8)v;
	p[1] = (wgpv_u8)(v >> 8);
	p[2] = (wgpv_u8)(v >> 16);
	p[3] = (wgpv_u8)(v >> 24);
}

static inline void wgpv_put16(wgpv_u8 *p, wgpv_u16 v)
{
	p[0] = (wgpv_u8)v;
	p[1] = (wgpv_u8)(v >> 8);
}

static inline void wgpv_copy4(wgpv_u8 *dst, const wgpv_u8 *src)
{
	int i;

	for (i = 0; i < WGPV_NUM_SA; i++)
		dst[i] = src[i];
}

static inline void wgpv_zero4(wgpv_u8 *m)
{
	int i;

	for (i = 0; i < WGPV_NUM_SA; i++)
		m[i] = 0;
}

static inline int wgpv_is_zero4(const wgpv_u8 *m)
{
	return !(m[0] | m[1] | m[2] | m[3]);
}

/*
 * A mask set patch 0005 accepts (its ariel_wgp_mask checks in gfx_v10_0_ariel_set_wgp_mask, the
 * patch's description: "Refused with one dev_warn and no write: ... a mask above 0x1f, a mask of 0
 * (an SA with no WGP is refused because it was never tested on this chip), masks with no WGP in
 * common (the always-on mask, their AND, would be 0)"): every mask 0x01..0x1f, any pattern, and an
 * AND that is not 0. A map from the variable gets the same refusals as one from the command line
 * (the proposal, "Safety").
 */
static inline int wgpv_masks_valid(const wgpv_u8 *m)
{
	wgpv_u32 aon = WGPV_MASK_MAX;
	int i;

	for (i = 0; i < WGPV_NUM_SA; i++) {
#if WGPV_MUTATION == 4
		if (!m[i]) /* control 4: an empty SA skipped, neither refused nor in the AND */
			continue;
#else
		if (!m[i])
			return 0;
#endif
		if (m[i] > WGPV_MASK_MAX)
			return 0;
		aon &= m[i];
	}
	return aon != 0;
}

/* The 32 bytes of a variable, its CRC included. */
static inline void wgpv_encode(const struct wgpv_var *v, wgpv_u8 *out)
{
	int i;

	wgpv_put32(out + 0, WGPV_MAGIC);
	wgpv_put16(out + 4, (wgpv_u16)WGPV_VERSION);
	wgpv_put16(out + 6, (wgpv_u16)WGPV_SIZE);
	wgpv_put32(out + 8, v->board_id);
	for (i = 0; i < WGPV_NUM_SA; i++) {
		out[12 + i] = v->validated[i];
		out[16 + i] = v->pending[i];
		out[20 + i] = v->oneshot[i];
	}
	out[24] = v->pending_state;
	out[25] = v->oneshot_state;
	out[26] = v->counter;
	out[27] = v->flags;
	wgpv_put32(out + WGPV_CRC_OFF, wgpv_crc32(out, WGPV_CRC_OFF));
}

/*
 * Decodes a variable's data (len its byte count). Refuses (and leaves *v undefined): a length
 * other than 32, a wrong magic, version, size or CRC, a state above 2, a pending map and a one-shot
 * count both active, an invalid mask set in a non-zero validated map, an active pending map or an
 * active one-shot map. Masks of an inactive entry (state 0) are not judged: the decision and the
 * operations never read them (they are written as 0). A refused variable means the fused map and
 * no write (the proposal, "Safety": "An absent, short or malformed variable means the fused map
 * and no register write").
 */
static inline enum wgpv_err wgpv_decode(const wgpv_u8 *buf, wgpv_u32 len, struct wgpv_var *v)
{
	int i;

	if (len != WGPV_SIZE)
		return WGPV_E_LEN;
	if (wgpv_get32(buf + 0) != WGPV_MAGIC)
		return WGPV_E_MAGIC;
	if (wgpv_get16(buf + 4) != WGPV_VERSION)
		return WGPV_E_VERSION;
	if (wgpv_get16(buf + 6) != WGPV_SIZE)
		return WGPV_E_SIZE;
#if WGPV_MUTATION != 5 /* control 5: the CRC not checked */
	if (wgpv_get32(buf + WGPV_CRC_OFF) != wgpv_crc32(buf, WGPV_CRC_OFF))
		return WGPV_E_CRC;
#endif
	v->board_id = wgpv_get32(buf + 8);
	for (i = 0; i < WGPV_NUM_SA; i++) {
		v->validated[i] = buf[12 + i];
		v->pending[i] = buf[16 + i];
		v->oneshot[i] = buf[20 + i];
	}
	v->pending_state = buf[24];
	v->oneshot_state = buf[25];
	v->counter = buf[26];
	v->flags = buf[27];
	if (v->pending_state > WGPV_TRIED || v->oneshot_state > WGPV_TRIED)
		return WGPV_E_STATE;
	if (v->pending_state != WGPV_NONE && v->oneshot_state != WGPV_NONE)
		return WGPV_E_BOTH;
	if (!wgpv_is_zero4(v->validated) && !wgpv_masks_valid(v->validated))
		return WGPV_E_VALIDATED;
	if (v->pending_state != WGPV_NONE && !wgpv_masks_valid(v->pending))
		return WGPV_E_PENDING;
	if (v->oneshot_state != WGPV_NONE && !wgpv_masks_valid(v->oneshot))
		return WGPV_E_ONESHOT;
	return WGPV_OK;
}

/* The command line's amdgpu.ariel_wgp_mask: absent (main's image), the token `fused`, or masks.
 * Since amendment 1 the token is not used: the ESP switch ARIEL/wgp-fused replaces it, handled by
 * wgp-boot before wgpv_decide (the empty option, no record read). */
enum wgpv_cmdline { WGPV_CMD_ABSENT = 0, WGPV_CMD_FUSED, WGPV_CMD_MASKS };

/*
 * What the boot does (before amdgpu loads). masks + source: what to apply and report (registers written only when
 * wgpv_source_writes_masks(source)). need_write: write var (32 bytes) to the variable and read it
 * back BEFORE applying masks. fallback_masks + fallback_source: what to apply and report instead
 * when that write fails or does not read back the same. Whenever a write is needed, the fallback
 * is the fused map (fallback-fused): a map that was not recorded as tried or counted is never
 * applied (2A: "a failed or unkept raise = the fused map"; the proposal's "a failed or unkept
 * write = the validated map" is narrowed to the fused map, the review of 2026-12-12: with writes
 * that keep failing, a validated map that went bad would otherwise be applied, uncounted, at every
 * boot). With need_write 0, var is all zero and the fallback equals the primary.
 */
struct wgpv_decision {
	wgpv_u8 masks[WGPV_NUM_SA];
	enum wgpv_source source;
	int need_write;
	wgpv_u8 var[WGPV_SIZE];
	wgpv_u8 fallback_masks[WGPV_NUM_SA];
	enum wgpv_source fallback_source;
};

static inline void wgpv_decide_set(struct wgpv_decision *d, const wgpv_u8 *m, enum wgpv_source s)
{
	wgpv_copy4(d->masks, m);
	d->source = s;
	wgpv_copy4(d->fallback_masks, m);
	d->fallback_source = s;
}

/*
 * The validated map's rule on nv (2A), shared by a boot that runs it as itself (as = validated)
 * and one that comes back to it after dropping a tried pending or one-shot entry (as =
 * fallback-validated): both apply the map, so both count the boot, and a validated map that went
 * bad hangs at most WGPV_DEMOTE_AT boots in total. At WGPV_DEMOTE_AT unconfirmed boots: demoted
 * (validated 0, flags bit 0, counter 0) and the fused map applied (fallback-fused), so the bad map
 * never comes back by itself; below: the counter raised, the map applied once the raise reads
 * back. A zero validated map (the fused map) is not counted: fused (fallback-fused when as is a
 * fallback). The caller sets need_write and encodes nv.
 */
static inline void wgpv_validated_rule(struct wgpv_var *nv, const wgpv_u8 *fused,
				       enum wgpv_source as, struct wgpv_decision *d)
{
	if (wgpv_is_zero4(nv->validated)) {
		wgpv_decide_set(d, fused, as == WGPV_SRC_VALIDATED ? WGPV_SRC_FUSED :
				WGPV_SRC_FALLBACK_FUSED);
		return;
	}
#if WGPV_MUTATION != 2 /* control 2: never demoted */
	if (nv->counter >= WGPV_DEMOTE_AT) {
		wgpv_zero4(nv->validated);
		nv->flags |= WGPV_FLAG_DEMOTED;
		nv->counter = 0;
		wgpv_decide_set(d, fused, WGPV_SRC_FALLBACK_FUSED);
		return;
	}
#endif
	nv->counter = (wgpv_u8)(nv->counter + 1);
	wgpv_copy4(d->masks, nv->validated);
	d->source = as;
	wgpv_copy4(d->fallback_masks, fused);
	d->fallback_source = WGPV_SRC_FALLBACK_FUSED;
}

/*
 * The decision before amdgpu's first init (the proposal, 1A's precedence as amended by amendment
 * 1, and 2A's rollback; wgp-boot reads the ESP switch and a missing data partition first):
 *  1. The command line wins and the variable is not read: masks -> cmdline (an invalid set ->
 *     fused, patch 0005's refusal: no write); the token `fused` -> fused.
 *  2. An absent (var_len 0) or refused variable -> fused, no write.
 *  3. A pending map (2A): untried -> marked tried, written and read back, then applied (the "tried"
 *     write lands before the masks); if that write fails, the fused map (fallback-fused). Tried ->
 *     dropped (state 0, masks 0), and in the same write the validated map's rule (counted as a
 *     validated boot, reported fallback-validated; demoted at WGPV_DEMOTE_AT); if that write fails,
 *     the fused map.
 *  4. A one-shot count: the same as a pending map, source oneshot. Its own boot does not touch the
 *     counter (2A: "a one-shot count's boot does not touch the counter"); the boot that drops it
 *     runs the validated map and so counts.
 *  5. A non-zero validated map: the validated map's rule (wgpv_validated_rule), source validated;
 *     a failed raise or demotion write = the fused map. User space clears the counter at `ready`
 *     after a validated or fallback-validated boot.
 *  6. A zero validated map (the fused map) -> fused, no write (a factory board writes nothing).
 */
static inline void wgpv_decide(enum wgpv_cmdline kind, const wgpv_u8 *cmd_masks,
			       const wgpv_u8 *var, wgpv_u32 var_len, const wgpv_u8 *fused,
			       struct wgpv_decision *d)
{
	struct wgpv_var v, nv;
	int i;

	for (i = 0; i < (int)WGPV_SIZE; i++)
		d->var[i] = 0;
	d->need_write = 0;

	if (kind == WGPV_CMD_MASKS) {
		if (wgpv_masks_valid(cmd_masks))
			wgpv_decide_set(d, cmd_masks, WGPV_SRC_CMDLINE);
		else
			wgpv_decide_set(d, fused, WGPV_SRC_FUSED);
		return;
	}
	if (kind == WGPV_CMD_FUSED || var_len == 0 || wgpv_decode(var, var_len, &v) != WGPV_OK) {
		wgpv_decide_set(d, fused, WGPV_SRC_FUSED);
		return;
	}
	nv = v;

	if (v.pending_state != WGPV_NONE || v.oneshot_state != WGPV_NONE) {
		int is_pending = v.pending_state != WGPV_NONE;
		wgpv_u8 *state = is_pending ? &nv.pending_state : &nv.oneshot_state;
		wgpv_u8 *masks = is_pending ? nv.pending : nv.oneshot;

		if (*state == WGPV_TRIED) {
			/* It was applied once and the boot never confirmed it: dropped, and this boot
			 * runs (and counts) the validated map. */
			*state = WGPV_NONE;
			wgpv_zero4(masks);
#if WGPV_MUTATION == 7 /* control 7: the drop does not count the validated boot */
			if (!wgpv_is_zero4(nv.validated))
				wgpv_decide_set(d, nv.validated, WGPV_SRC_FALLBACK_VALIDATED);
			else
#endif
			wgpv_validated_rule(&nv, fused, WGPV_SRC_FALLBACK_VALIDATED, d);
		} else {
#if WGPV_MUTATION != 1 /* control 1: never marked tried */
			*state = WGPV_TRIED;
#endif
			wgpv_copy4(d->masks, masks);
			d->source = is_pending ? WGPV_SRC_PENDING : WGPV_SRC_ONESHOT;
			wgpv_copy4(d->fallback_masks, fused);
			d->fallback_source = WGPV_SRC_FALLBACK_FUSED;
#if WGPV_MUTATION == 8 /* control 8: a failed tried-write falls back to an uncounted validated */
			if (!wgpv_is_zero4(v.validated)) {
				wgpv_copy4(d->fallback_masks, v.validated);
				d->fallback_source = WGPV_SRC_FALLBACK_VALIDATED;
			}
#endif
		}
		d->need_write = 1;
		wgpv_encode(&nv, d->var);
		return;
	}

	if (wgpv_is_zero4(v.validated)) {
		wgpv_decide_set(d, fused, WGPV_SRC_FUSED);
		return;
	}
	wgpv_validated_rule(&nv, fused, WGPV_SRC_VALIDATED, d);
	d->need_write = 1;
	wgpv_encode(&nv, d->var);
}

/*
 * User space's operations (step 3's writer) on a decoded variable; each returns WGPV_OK and the
 * new 32 bytes in out, or WGPV_E_REFUSED and leaves out untouched. The caller writes out only when
 * it differs from what it read (2A: "every write only when the value changes").
 */

/* A new variable for this board: every entry the fused map, nothing pending, counter 0. */
static inline enum wgpv_err wgpv_op_init(wgpv_u32 board_id, wgpv_u8 *out)
{
	struct wgpv_var v;

	v.board_id = board_id;
	wgpv_zero4(v.validated);
	wgpv_zero4(v.pending);
	wgpv_zero4(v.oneshot);
	v.pending_state = WGPV_NONE;
	v.oneshot_state = WGPV_NONE;
	v.counter = 0;
	v.flags = 0;
	wgpv_encode(&v, out);
	return WGPV_OK;
}

/* A map to try at the next start (the map editor's "applies at the next start"). Refused while a
 * one-shot count is set (2A: never coexist) or for an invalid mask set; a pending map already set
 * (tried or not) is replaced, untried. */
static inline enum wgpv_err wgpv_op_set_pending(const struct wgpv_var *in, const wgpv_u8 *m,
						wgpv_u8 *out)
{
	struct wgpv_var v = *in;

	if (in->oneshot_state != WGPV_NONE || !wgpv_masks_valid(m))
		return WGPV_E_REFUSED;
	wgpv_copy4(v.pending, m);
	v.pending_state = WGPV_UNTRIED;
	wgpv_encode(&v, out);
	return WGPV_OK;
}

/* A title's count for the next start only (3A). Refused while a pending map is set or for an
 * invalid mask set; a one-shot count already set is replaced, untried. */
static inline enum wgpv_err wgpv_op_set_oneshot(const struct wgpv_var *in, const wgpv_u8 *m,
						wgpv_u8 *out)
{
	struct wgpv_var v = *in;

	if (in->pending_state != WGPV_NONE || !wgpv_masks_valid(m))
		return WGPV_E_REFUSED;
	wgpv_copy4(v.oneshot, m);
	v.oneshot_state = WGPV_UNTRIED;
	wgpv_encode(&v, out);
	return WGPV_OK;
}

/* The pending map becomes the validated one, after its health test passed in the boot that tried
 * it: only when that boot's source is pending, and the variable still holds the map that boot
 * tried (state tried; a pending map set again since is untried and refused). Counter 0, the
 * demotion flag cleared. */
static inline enum wgpv_err wgpv_op_promote(const struct wgpv_var *in, enum wgpv_source boot,
					    wgpv_u8 *out)
{
	struct wgpv_var v = *in;

	if (boot != WGPV_SRC_PENDING || in->pending_state != WGPV_TRIED)
		return WGPV_E_REFUSED;
	wgpv_copy4(v.validated, in->pending);
	wgpv_zero4(v.pending);
	v.pending_state = WGPV_NONE;
	v.counter = 0;
	v.flags = (wgpv_u8)(v.flags & ~WGPV_FLAG_DEMOTED);
	wgpv_encode(&v, out);
	return WGPV_OK;
}

/* The boot counter cleared at `ready`: only after a boot that ran the validated map as counted,
 * source validated or fallback-validated (the proposal, "The map, decided once": "the counter is
 * cleared only after `validated`"; fallback-validated is a counted run of the same map since the
 * review of 2026-12-12, wgpv_validated_rule). */
static inline enum wgpv_err wgpv_op_clear_counter(const struct wgpv_var *in, enum wgpv_source boot,
						  wgpv_u8 *out)
{
	struct wgpv_var v = *in;

#if WGPV_MUTATION != 3 /* control 3: the source ignored */
	if (boot != WGPV_SRC_VALIDATED && boot != WGPV_SRC_FALLBACK_VALIDATED)
		return WGPV_E_REFUSED;
#endif
	v.counter = 0;
	wgpv_encode(&v, out);
	return WGPV_OK;
}

/* A one-shot count that reached `ready` ended (3A: the board keeps the count until its next start,
 * which returns to the map): only after a boot whose source is oneshot and while the variable
 * still holds the count that boot tried. The entry is cleared (state 0, masks 0), so the next start
 * runs the map as `validated`, not as a fallback; a one-shot boot that hung before `ready` never
 * gets here and its next start still reports fallback-validated (wgpv_decide). */
static inline enum wgpv_err wgpv_op_end_oneshot(const struct wgpv_var *in, enum wgpv_source boot,
						wgpv_u8 *out)
{
	struct wgpv_var v = *in;

#if WGPV_MUTATION != 6 /* control 6: the source and state ignored */
	if (boot != WGPV_SRC_ONESHOT || in->oneshot_state != WGPV_TRIED)
		return WGPV_E_REFUSED;
#endif
	wgpv_zero4(v.oneshot);
	v.oneshot_state = WGPV_NONE;
	wgpv_encode(&v, out);
	return WGPV_OK;
}

/* The pending map withdrawn (tried or not). */
static inline enum wgpv_err wgpv_op_cancel_pending(const struct wgpv_var *in, wgpv_u8 *out)
{
	struct wgpv_var v = *in;

	wgpv_zero4(v.pending);
	v.pending_state = WGPV_NONE;
	wgpv_encode(&v, out);
	return WGPV_OK;
}

/* The pending map rejected after its health test failed (sdk/PROPOSAL-cu-map-boot.md, "Step 3 as
 * built", point 4: the check at the end of the bring-up): only after a boot whose source is pending
 * and while the record still holds the map that boot tried (state tried), as wgpv_op_promote. The
 * entry is dropped (state 0, masks 0); the validated map, the counter and the flags stay, so the
 * next start runs the validated map as `validated` (counted), not as a fallback. The failure
 * itself is recorded in wgp-health (system/libs/wgp_map.h), not here. */
static inline enum wgpv_err wgpv_op_reject(const struct wgpv_var *in, enum wgpv_source boot,
					   wgpv_u8 *out)
{
	struct wgpv_var v = *in;

#if WGPV_MUTATION != 10 /* control 10: the source and state ignored */
	if (boot != WGPV_SRC_PENDING || in->pending_state != WGPV_TRIED)
		return WGPV_E_REFUSED;
#endif
	wgpv_zero4(v.pending);
	v.pending_state = WGPV_NONE;
	wgpv_encode(&v, out);
	return WGPV_OK;
}

/* The factory map restored (step 3, the user's "restore factory"; sdk/PROPOSAL-cu-map-boot.md,
 * "Step 3 as built", point 1): the validated map set to the fused map (all zero), the pending and
 * the one-shot entries cleared (state 0, masks 0), the counter 0 and the flags cleared, the board
 * id kept. Never refused: the fused map is what every failure falls back to, so restoring it is
 * safe after any boot (not-applied included). The next start is `fused`, no write. */
static inline enum wgpv_err wgpv_op_restore_factory(const struct wgpv_var *in, wgpv_u8 *out)
{
	struct wgpv_var v = *in;

	wgpv_zero4(v.validated);
#if WGPV_MUTATION != 9 /* control 9: the pending entry left in place */
	wgpv_zero4(v.pending);
	v.pending_state = WGPV_NONE;
#endif
	wgpv_zero4(v.oneshot);
	v.oneshot_state = WGPV_NONE;
	v.counter = 0;
	v.flags = 0;
	wgpv_encode(&v, out);
	return WGPV_OK;
}

#endif /* ARIEL_WGP_VAR_H */
