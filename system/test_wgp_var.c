// SPDX-License-Identifier: MIT
/*
 * Project Ariel - host test of libs/wgp_var.h, the user's WGP map record (an EFI variable in 1A,
 * a file since the proposal's amendment 1; the boot's model below still says NVRAM)
 * (sdk/PROPOSAL-cu-map-boot.md, step 1, its Checks 1 and 2). CPU only, make check-wgp-var.
 *
 * 1. The layout and the parser (Check 1):
 *    - the CRC-32's check value ("123456789" -> 0xCBF43926) and a variable built here byte by byte
 *      from the layout table (not through wgpv_encode) equal to wgpv_encode's bytes;
 *    - the validity of a mask set against a reference predicate written apart (bits, not the
 *      header's loop), over every set of four masks taken from 0x00..0x21 and 0x3f, 0x80, 0xff
 *      (37^4 sets), and patch 0005's examples by name (0x1f,0x00,0x1f,0x1f refused, the proposal's
 *      control; 0x17,0x0f,0x1d,0x0f accepted; 0x10,0x08,... refused for their AND);
 *    - the decoder over every set of four masks from 0x00..0x20 (33^4) in each of the validated,
 *      the active pending and the active one-shot entries: accepted exactly when the reference
 *      accepts (or, for validated, all zero);
 *    - refusals: every length but 32 (0..64), a wrong magic, version or size (re-CRC'd so the
 *      field itself is judged), the CRC field changed, every single-bit flip of the 32 bytes, a
 *      state of 3..255, a pending map and a one-shot count both active. An inactive entry's masks
 *      are not judged (recorded choice, wgpv_decode's comment).
 * 2. The decision at the first init (Check 2), each branch by itself: the command line's masks
 *    (valid and invalid) and its `fused` ignore the variable, whatever it holds; an absent or
 *    refused variable; pending tried / untried; one-shot tried / untried (the counter untouched);
 *    validated at counters 0..2 (raised) and 3..5 (demoted); validated zero; every reported
 *    source and its fallback.
 * 3. Boots simulated on a model of the board: NVRAM (absent, or 32 bytes), writes that fail or are
 *    not kept, maps that hang the board at init, the first init's decision applied and cached (a
 *    later init, resume or reset, reuses the cache: that cache is patch 0005's, modelled here as
 *    the caller of wgpv_decide), and user space at `ready` (the counter cleared after a validated
 *    boot, a pending map promoted after a pending boot whose health test passed):
 *    factory board; a good pending map promoted; a pending map that hangs is applied once, then the
 *    validated map comes back; a validated map that went bad hangs 3 boots, the 4th runs fused
 *    and the variable holds the fused map with flags bit 0; a failed tried-write and an unkept one
 *    fall back to the fused map; a failed counter raise runs fused; with writes that always fail
 *    and a bad validated map no boot hangs; dropping a tried pending / one-shot entry counts the
 *    validated boot (a bad validated map hangs 3 boots in total, then fused and demoted); a failed
 *    demotion or drop write still runs fused; a one-shot count's boot leaves the counter, is
 *    ended at `ready` (wgpv_op_end_oneshot) and the next boot is `validated`, while a hanging
 *    one-shot is applied once and the next boot is fallback-validated; the command line's masks
 *    and `fused` leave the variable untouched; promote, clear and end_oneshot gated by the boot's
 *    source (and the entry's state); a later init returns the cached map.
 * Controls (WGPV_MUTATION, make check-wgp-var): 1 never marks tried: "[bad] tried"; 2 never
 * demotes at 3: "[bad] demote"; 3 clear_counter ignores the source: "[bad] gate"; 4 the validity
 * check skips an empty SA: "[bad] valid"; 5 the CRC not checked: "[bad] crc"; 6 end_oneshot
 * ignores the source and state: "[bad] gate"; 7 dropping a tried entry does not count the
 * validated boot: "[bad] demote"; 8 a failed tried-write falls back to an uncounted validated map:
 * "[bad] fallback"; 9 restore_factory leaves the pending entry: "[bad] restore"; 10 reject ignores
 * the source and the entry's state: "[bad] reject".
 * Exit 0 = no [bad] line.
 */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "libs/wgp_var.h"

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

/* The reference predicate (patch 0005's refusals restated on bits): no bit above bit 4, at least
 * one bit in every SA, and one bit position set in all four. */
static int ref_valid(const uint8_t *m)
{
	int i, w, common = 0;

	for (i = 0; i < 4; i++) {
		if (m[i] & ~0x1fu)
			return 0;
		if (__builtin_popcount(m[i]) == 0)
			return 0;
	}
	for (w = 0; w < 5; w++)
		if (((m[0] >> w) & 1) && ((m[1] >> w) & 1) && ((m[2] >> w) & 1) && ((m[3] >> w) & 1))
			common = 1;
	return common;
}

static void set4(uint8_t *m, unsigned a, unsigned b, unsigned c, unsigned d)
{
	m[0] = (uint8_t)a; m[1] = (uint8_t)b; m[2] = (uint8_t)c; m[3] = (uint8_t)d;
}

static int eq4(const uint8_t *a, const uint8_t *b)
{
	return !memcmp(a, b, 4);
}

static void zero_var(struct wgpv_var *v, uint32_t id)
{
	memset(v, 0, sizeof(*v));
	v->board_id = id;
}

/* ---- 1. layout and parser ---- */

static void check_crc_and_layout(void)
{
	static const uint8_t digits[] = "123456789";
	struct wgpv_var v, d;
	uint8_t want[32], got[32];
	uint32_t crc;
	int i;

	crc = wgpv_crc32(digits, 9);
	if (crc != 0xCBF43926u)
		bad("crc", "check value 0x%08x, want 0xcbf43926", crc);

	zero_var(&v, 0xA1B2C3D4u);
	set4(v.validated, 0x1f, 0x0f, 0x1f, 0x0f);
	set4(v.pending, 0x17, 0x0f, 0x1d, 0x0f);
	v.pending_state = WGPV_UNTRIED;
	v.counter = 2;
	v.flags = 1;
	/* The layout table, by hand. */
	memset(want, 0, sizeof(want));
	want[0] = 'A'; want[1] = 'W'; want[2] = 'G'; want[3] = 'P';
	want[4] = 1; want[5] = 0; want[6] = 32; want[7] = 0;
	want[8] = 0xD4; want[9] = 0xC3; want[10] = 0xB2; want[11] = 0xA1;
	want[12] = 0x1f; want[13] = 0x0f; want[14] = 0x1f; want[15] = 0x0f;
	want[16] = 0x17; want[17] = 0x0f; want[18] = 0x1d; want[19] = 0x0f;
	want[24] = 1; want[26] = 2; want[27] = 1;
	crc = wgpv_crc32(want, 28);
	for (i = 0; i < 4; i++)
		want[28 + i] = (uint8_t)(crc >> (8 * i));
	wgpv_encode(&v, got);
	if (memcmp(want, got, 32))
		bad("layout", "wgpv_encode differs from the layout table");
	if (wgpv_decode(want, 32, &d) != WGPV_OK || memcmp(&d, &v, sizeof(v)))
		bad("layout", "the layout table does not decode to its fields");
}

static void check_validity(void)
{
	uint8_t vals[37], m[4];
	int n = 0, a, b, c, e, mism = 0;
	long accepted = 0;

	for (a = 0; a <= 0x21; a++)
		vals[n++] = (uint8_t)a;
	vals[n++] = 0x3f; vals[n++] = 0x80; vals[n++] = 0xff;
	for (a = 0; a < n; a++)
		for (b = 0; b < n; b++)
			for (c = 0; c < n; c++)
				for (e = 0; e < n; e++) {
					int got, want;

					set4(m, vals[a], vals[b], vals[c], vals[e]);
					got = wgpv_masks_valid(m);
					want = ref_valid(m);
					accepted += want;
					if (!!got != want && mism++ < 5)
						bad("valid", "masks %02x,%02x,%02x,%02x: header %d, reference %d",
						    m[0], m[1], m[2], m[3], got, want);
				}
	if (mism > 5)
		bad("valid", "%d mask sets differ in all", mism);
	printf("[wgp_var] validity: %d^4 mask sets, %ld valid, %d differ from the reference\n", n,
	       accepted, mism);

	/* By name: the proposal's control and patch 0005's examples. */
	set4(m, 0x1f, 0x00, 0x1f, 0x1f);
	if (wgpv_masks_valid(m))
		bad("valid", "0x1f,0x00,0x1f,0x1f (an empty SA) accepted");
	set4(m, 0x17, 0x0f, 0x1d, 0x0f);
	if (!wgpv_masks_valid(m))
		bad("valid", "0x17,0x0f,0x1d,0x0f (the 2026-12-12 batch's map) refused");
	set4(m, 0x1f, 0x0f, 0x1f, 0x0f);
	if (!wgpv_masks_valid(m))
		bad("valid", "0x1f,0x0f,0x1f,0x0f (36 CUs) refused");
	set4(m, 0x10, 0x08, 0x1f, 0x1f);
	if (wgpv_masks_valid(m))
		bad("valid", "0x10,0x08,0x1f,0x1f (AND 0) accepted");
	set4(m, 0x20, 0x1f, 0x1f, 0x1f);
	if (wgpv_masks_valid(m))
		bad("valid", "0x20,... (above 0x1f) accepted");
}

/* The decoder judges a mask set in each entry as the reference does. */
static void check_decode_masks(void)
{
	struct wgpv_var v, d;
	uint8_t buf[32], m[4];
	int which, a, b, c, e, mism[3] = { 0, 0, 0 };
	static const char *names[3] = { "validated", "pending", "oneshot" };

	for (which = 0; which < 3; which++)
		for (a = 0; a <= 0x20; a++)
			for (b = 0; b <= 0x20; b++)
				for (c = 0; c <= 0x20; c++)
					for (e = 0; e <= 0x20; e++) {
						enum wgpv_err r;
						int want;

						set4(m, a, b, c, e);
						zero_var(&v, 7);
						if (which == 0) {
							memcpy(v.validated, m, 4);
							want = ref_valid(m) || (!a && !b && !c && !e);
						} else if (which == 1) {
							memcpy(v.pending, m, 4);
							v.pending_state = WGPV_UNTRIED;
							want = ref_valid(m);
						} else {
							memcpy(v.oneshot, m, 4);
							v.oneshot_state = WGPV_TRIED;
							want = ref_valid(m);
						}
						wgpv_encode(&v, buf);
						r = wgpv_decode(buf, 32, &d);
						if ((r == WGPV_OK) != want && mism[which]++ < 3)
							bad("valid", "decode %s %02x,%02x,%02x,%02x: %s, want %s",
							    names[which], a, b, c, e, wgpv_err_name(r),
							    want ? "ok" : "refused");
					}
	printf("[wgp_var] decode: 33^4 mask sets in each entry, %d/%d/%d differ (validated/pending/oneshot)\n",
	       mism[0], mism[1], mism[2]);
}

static void check_decode_refusals(void)
{
	struct wgpv_var v, d;
	uint8_t good[32], buf[80];
	uint32_t crc;
	int len, i, bit, s;
	enum wgpv_err r;

	zero_var(&v, 0x12345678u);
	set4(v.validated, 0x1f, 0x0f, 0x1f, 0x0f);
	set4(v.pending, 0x17, 0x0f, 0x1d, 0x0f);
	v.pending_state = WGPV_UNTRIED;
	v.counter = 1;
	wgpv_encode(&v, good);
	if (wgpv_decode(good, 32, &d) != WGPV_OK)
		bad("decode", "a valid variable refused");

	/* Short and oversize (the bytes past 32 zero, the first 32 a valid variable). */
	memset(buf, 0, sizeof(buf));
	memcpy(buf, good, 32);
	for (len = 0; len <= 64; len++) {
		if (len == 32)
			continue;
		r = wgpv_decode(buf, (uint32_t)len, &d);
		if (r != WGPV_E_LEN)
			bad("decode", "length %d: %s, want length", len, wgpv_err_name(r));
	}

	/* A field changed, the CRC recomputed: the field itself must be refused. */
	struct { int off, width; uint32_t val; enum wgpv_err want; } fld[] = {
		{ 0, 4, 0x50475742u, WGPV_E_MAGIC }, { 0, 4, 0, WGPV_E_MAGIC },
		{ 0, 4, 0x41574750u, WGPV_E_MAGIC }, /* "AWGP" read big-endian */
		{ 4, 2, 0, WGPV_E_VERSION }, { 4, 2, 2, WGPV_E_VERSION }, { 4, 2, 0x0100, WGPV_E_VERSION },
		{ 6, 2, 31, WGPV_E_SIZE }, { 6, 2, 33, WGPV_E_SIZE }, { 6, 2, 0, WGPV_E_SIZE },
		{ 25, 1, WGPV_UNTRIED, WGPV_E_BOTH }, { 25, 1, WGPV_TRIED, WGPV_E_BOTH },
	};
	for (i = 0; i < (int)(sizeof(fld) / sizeof(fld[0])); i++) {
		memcpy(buf, good, 32);
		for (s = 0; s < fld[i].width; s++)
			buf[fld[i].off + s] = (uint8_t)(fld[i].val >> (8 * s));
		if (fld[i].off == 25) /* the one-shot active: needs valid masks to reach the both check */
			set4(buf + 20, 0x0f, 0x0f, 0x0f, 0x0f);
		crc = wgpv_crc32(buf, 28);
		for (s = 0; s < 4; s++)
			buf[28 + s] = (uint8_t)(crc >> (8 * s));
		r = wgpv_decode(buf, 32, &d);
		if (r != fld[i].want)
			bad("decode", "offset %d = 0x%x: %s, want %s", fld[i].off, fld[i].val,
			    wgpv_err_name(r), wgpv_err_name(fld[i].want));
	}
	/* States 3..255 in either entry. */
	for (s = 3; s <= 255; s++) {
		for (i = 24; i <= 25; i++) {
			memcpy(buf, good, 32);
			buf[i] = (uint8_t)s;
			if (i == 25)
				buf[24] = 0;
			crc = wgpv_crc32(buf, 28);
			for (bit = 0; bit < 4; bit++)
				buf[28 + bit] = (uint8_t)(crc >> (8 * bit));
			r = wgpv_decode(buf, 32, &d);
			if (r != WGPV_E_STATE)
				bad("decode", "state byte %d = %d: %s, want state", i, s, wgpv_err_name(r));
		}
	}
	/* The CRC field itself changed. */
	memcpy(buf, good, 32);
	buf[28] ^= 0x01;
	r = wgpv_decode(buf, 32, &d);
	if (r != WGPV_E_CRC)
		bad("crc", "CRC field changed: %s, want crc", wgpv_err_name(r));
	/* Every single-bit flip of the 32 bytes is refused (most by the CRC alone: a flip in a mask, the
	 * board id, the counter or the flags leaves every other check satisfied). */
	{
		int accepted = 0;

		for (bit = 0; bit < 256; bit++) {
			memcpy(buf, good, 32);
			buf[bit / 8] ^= (uint8_t)(1u << (bit % 8));
			r = wgpv_decode(buf, 32, &d);
			if (r == WGPV_OK && accepted++ < 3)
				bad("crc", "bit %d flipped (byte %d) accepted", bit, bit / 8);
		}
		if (accepted > 3)
			bad("crc", "%d of 256 single-bit flips accepted", accepted);
	}
	/* An inactive entry's masks are not judged (the recorded choice). */
	memcpy(buf, good, 32);
	buf[24] = 0;
	set4(buf + 16, 0xff, 0x00, 0xff, 0x00);
	crc = wgpv_crc32(buf, 28);
	for (s = 0; s < 4; s++)
		buf[28 + s] = (uint8_t)(crc >> (8 * s));
	if (wgpv_decode(buf, 32, &d) != WGPV_OK)
		bad("decode", "an inactive pending entry's masks were judged");
}

/* ---- 2. the decision, branch by branch ---- */

static const uint8_t FUSED[4] = { 0x07, 0x07, 0x07, 0x07 }; /* 24 CUs, the board's factory map */
static const uint8_t GOOD[4] = { 0x1f, 0x0f, 0x1f, 0x0f };  /* 36 CUs */
static const uint8_t OTHER[4] = { 0x17, 0x0f, 0x1d, 0x0f }; /* 32 CUs */

static void expect(const char *tag, const char *what, const struct wgpv_decision *d,
		   const uint8_t *m, enum wgpv_source s, int write, const uint8_t *fbm,
		   enum wgpv_source fbs)
{
	if (!eq4(d->masks, m) || d->source != s || !!d->need_write != write ||
	    !eq4(d->fallback_masks, fbm) || d->fallback_source != fbs)
		bad(tag, "%s: got %02x,%02x,%02x,%02x %s write %d fallback %02x,%02x,%02x,%02x %s; want "
		    "%02x,%02x,%02x,%02x %s write %d fallback %02x,%02x,%02x,%02x %s", what,
		    d->masks[0], d->masks[1], d->masks[2], d->masks[3], wgpv_source_name(d->source),
		    d->need_write, d->fallback_masks[0], d->fallback_masks[1], d->fallback_masks[2],
		    d->fallback_masks[3], wgpv_source_name(d->fallback_source), m[0], m[1], m[2], m[3],
		    wgpv_source_name(s), write, fbm[0], fbm[1], fbm[2], fbm[3], wgpv_source_name(fbs));
}

/* The variable written by a decision, decoded. */
static struct wgpv_var written(const char *tag, const char *what, const struct wgpv_decision *d)
{
	struct wgpv_var v;

	memset(&v, 0, sizeof(v));
	if (wgpv_decode(d->var, 32, &v) != WGPV_OK)
		bad(tag, "%s: the written variable does not decode", what);
	return v;
}

static void check_decide(void)
{
	struct wgpv_decision d;
	struct wgpv_var v, w;
	uint8_t buf[32], m[4];
	int k, c, ps, os, vz;
	static const uint8_t zero[4] = { 0, 0, 0, 0 };

	/* The command line ignores the variable, whatever it holds (every state combination, a
	 * refused variable, none). */
	for (ps = 0; ps <= 2; ps++)
		for (os = 0; os <= 2; os++)
			for (vz = 0; vz <= 1; vz++)
				for (c = 0; c <= 4; c++) {
					if (ps && os)
						continue;
					zero_var(&v, 1);
					if (!vz)
						memcpy(v.validated, OTHER, 4);
					memcpy(v.pending, ps ? GOOD : zero, 4);
					memcpy(v.oneshot, os ? GOOD : zero, 4);
					v.pending_state = (uint8_t)ps;
					v.oneshot_state = (uint8_t)os;
					v.counter = (uint8_t)c;
					wgpv_encode(&v, buf);
					wgpv_decide(WGPV_CMD_MASKS, OTHER, buf, 32, FUSED, &d);
					expect("cmdline", "cmdline masks", &d, OTHER, WGPV_SRC_CMDLINE, 0,
					       OTHER, WGPV_SRC_CMDLINE);
					set4(m, 0x1f, 0x00, 0x1f, 0x1f);
					wgpv_decide(WGPV_CMD_MASKS, m, buf, 32, FUSED, &d);
					expect("cmdline", "invalid cmdline masks", &d, FUSED, WGPV_SRC_FUSED, 0,
					       FUSED, WGPV_SRC_FUSED);
					wgpv_decide(WGPV_CMD_FUSED, NULL, buf, 32, FUSED, &d);
					expect("cmdline", "cmdline fused", &d, FUSED, WGPV_SRC_FUSED, 0, FUSED,
					       WGPV_SRC_FUSED);
				}

	/* No variable, a refused one. */
	wgpv_decide(WGPV_CMD_ABSENT, NULL, NULL, 0, FUSED, &d);
	expect("decide", "absent", &d, FUSED, WGPV_SRC_FUSED, 0, FUSED, WGPV_SRC_FUSED);
	zero_var(&v, 1);
	memcpy(v.validated, GOOD, 4);
	wgpv_encode(&v, buf);
	buf[12] ^= 0x10; /* CRC now wrong */
	wgpv_decide(WGPV_CMD_ABSENT, NULL, buf, 32, FUSED, &d);
	expect("crc", "a corrupted variable", &d, FUSED, WGPV_SRC_FUSED, 0, FUSED, WGPV_SRC_FUSED);
	wgpv_encode(&v, buf);
	wgpv_decide(WGPV_CMD_ABSENT, NULL, buf, 31, FUSED, &d);
	expect("decide", "a short variable", &d, FUSED, WGPV_SRC_FUSED, 0, FUSED, WGPV_SRC_FUSED);

	/* Pending and one-shot, over a validated map and over the fused one, counters 0..4. */
	for (k = 0; k < 2; k++) /* 0 pending, 1 oneshot */
		for (vz = 0; vz <= 1; vz++)
			for (c = 0; c <= 4; c++) {
				enum wgpv_source me = k ? WGPV_SRC_ONESHOT : WGPV_SRC_PENDING;
				char what[64];

				zero_var(&v, 9);
				if (!vz)
					memcpy(v.validated, OTHER, 4);
				memcpy(k ? v.oneshot : v.pending, GOOD, 4);
				*(k ? &v.oneshot_state : &v.pending_state) = WGPV_UNTRIED;
				v.counter = (uint8_t)c;
				v.flags = (uint8_t)(c & 1);
				wgpv_encode(&v, buf);
				snprintf(what, sizeof(what), "%s untried, validated %s, counter %d",
					 wgpv_source_name(me), vz ? "zero" : "set", c);
				wgpv_decide(WGPV_CMD_ABSENT, NULL, buf, 32, FUSED, &d);
				/* A failed tried-write: always the fused map (never an uncounted validated). */
				expect("fallback", what, &d, GOOD, me, 1, FUSED, WGPV_SRC_FALLBACK_FUSED);
				w = written("decide", what, &d);
				if ((k ? w.oneshot_state : w.pending_state) != WGPV_TRIED)
					bad("tried", "%s: not marked tried", what);
				if (w.counter != c || w.flags != v.flags || !eq4(w.validated, v.validated) ||
				    !eq4(k ? w.oneshot : w.pending, GOOD) || w.board_id != 9)
					bad("decide", "%s: other fields changed", what);

				*(k ? &v.oneshot_state : &v.pending_state) = WGPV_TRIED;
				wgpv_encode(&v, buf);
				snprintf(what, sizeof(what), "%s tried, validated %s, counter %d",
					 wgpv_source_name(me), vz ? "zero" : "set", c);
				wgpv_decide(WGPV_CMD_ABSENT, NULL, buf, 32, FUSED, &d);
				w = written("decide", what, &d);
				if (w.pending_state || w.oneshot_state || !eq4(w.pending, zero) ||
				    !eq4(w.oneshot, zero))
					bad("decide", "%s: not cleared", what);
				if (vz) {
					/* The fused map: not counted. */
					expect("decide", what, &d, FUSED, WGPV_SRC_FALLBACK_FUSED, 1, FUSED,
					       WGPV_SRC_FALLBACK_FUSED);
					if (w.counter != c || w.flags != v.flags || !eq4(w.validated, zero))
						bad("decide", "%s: other fields changed", what);
				} else if (c < 3) {
					/* The validated map, counted in the same write. */
					expect("decide", what, &d, OTHER, WGPV_SRC_FALLBACK_VALIDATED, 1, FUSED,
					       WGPV_SRC_FALLBACK_FUSED);
					if (w.counter != c + 1 || w.flags != v.flags || !eq4(w.validated, OTHER))
						bad("demote", "%s: counter %d, want %d (the drop counts the boot)",
						    what, w.counter, c + 1);
				} else {
					/* Demoted in the same write. */
					expect("demote", what, &d, FUSED, WGPV_SRC_FALLBACK_FUSED, 1, FUSED,
					       WGPV_SRC_FALLBACK_FUSED);
					if (!eq4(w.validated, zero) || !(w.flags & WGPV_FLAG_DEMOTED) || w.counter)
						bad("demote", "%s: not demoted", what);
				}
			}

	/* Validated: raised below 3, demoted at 3 and above. */
	for (c = 0; c <= 5; c++) {
		char what[64];

		zero_var(&v, 9);
		memcpy(v.validated, OTHER, 4);
		v.counter = (uint8_t)c;
		wgpv_encode(&v, buf);
		snprintf(what, sizeof(what), "validated, counter %d", c);
		wgpv_decide(WGPV_CMD_ABSENT, NULL, buf, 32, FUSED, &d);
		w = written(c >= 3 ? "demote" : "decide", what, &d);
		if (c < 3) {
			expect("decide", what, &d, OTHER, WGPV_SRC_VALIDATED, 1, FUSED,
			       WGPV_SRC_FALLBACK_FUSED);
			if (w.counter != c + 1 || !eq4(w.validated, OTHER) || w.flags)
				bad("decide", "%s: counter %d, want %d", what, w.counter, c + 1);
		} else {
			expect("demote", what, &d, FUSED, WGPV_SRC_FALLBACK_FUSED, 1, FUSED,
			       WGPV_SRC_FALLBACK_FUSED);
			if (!eq4(w.validated, zero) || w.flags != WGPV_FLAG_DEMOTED || w.counter)
				bad("demote", "%s: validated %02x.. flags %d counter %d, want 0, 1, 0", what,
				    w.validated[0], w.flags, w.counter);
		}
	}
	/* Validated zero: nothing written, at any counter. */
	for (c = 0; c <= 5; c++) {
		zero_var(&v, 9);
		v.counter = (uint8_t)c;
		v.flags = 1;
		wgpv_encode(&v, buf);
		wgpv_decide(WGPV_CMD_ABSENT, NULL, buf, 32, FUSED, &d);
		expect("decide", "validated zero", &d, FUSED, WGPV_SRC_FUSED, 0, FUSED, WGPV_SRC_FUSED);
	}

	/* Every source has its name; the fused ones write no register. */
	{
		static const char *want[WGPV_SRC_COUNT] = { "cmdline", "fused", "validated", "pending",
			"oneshot", "fallback-validated", "fallback-fused" };
		static const int writes[WGPV_SRC_COUNT] = { 1, 0, 1, 1, 1, 1, 0 };

		for (k = 0; k < WGPV_SRC_COUNT; k++) {
			if (strcmp(wgpv_source_name((enum wgpv_source)k), want[k]))
				bad("decide", "source %d named %s, want %s", k,
				    wgpv_source_name((enum wgpv_source)k), want[k]);
			if (wgpv_source_writes_masks((enum wgpv_source)k) != writes[k])
				bad("decide", "source %s writes masks %d", want[k], !writes[k]);
		}
	}
}

/* ---- 3. boots on a model of the board ---- */

struct board {
	int has_var;
	uint8_t nv[32];
	uint32_t board_id;
	int fail_writes;   /* the next n writes fail (SetVariable error) */
	int unkept_writes; /* the next n writes report success but do not stick */
	uint8_t hang[4][4]; /* maps that hang the board at init */
	int nhang;
	uint8_t sick[4][4]; /* maps that boot but fail the health test */
	int nsick;
	int writes;         /* kernel and user writes that stuck */
	/* patch 0005's cache: decided once at the first init of a boot */
	int inited;
	uint8_t cached[4];
	enum wgpv_source cached_src;
};

struct boot {
	enum wgpv_source src;
	uint8_t masks[4];
	int hung;
};

static int in_list(const uint8_t (*l)[4], int n, const uint8_t *m)
{
	int i;

	for (i = 0; i < n; i++)
		if (eq4(l[i], m))
			return 1;
	return 0;
}

/* SetVariable then GetVariable: 1 when the bytes read back equal what was written. */
static int nv_write(struct board *b, const uint8_t *bytes)
{
	if (b->fail_writes > 0) {
		b->fail_writes--;
		return 0;
	}
	if (b->unkept_writes > 0) {
		b->unkept_writes--;
		return b->has_var && !memcmp(b->nv, bytes, 32);
	}
	memcpy(b->nv, bytes, 32);
	b->has_var = 1;
	b->writes++;
	return 1;
}

/* amdgpu's init: the first one of a boot decides (wgpv_decide), writes and reads back, applies
 * and caches; a later one (resume, reset) returns the cache and touches nothing. */
static void hw_init(struct board *b, enum wgpv_cmdline kind, const uint8_t *cmd, struct boot *r)
{
	struct wgpv_decision d;

	if (!b->inited) {
		wgpv_decide(kind, cmd, b->has_var ? b->nv : NULL, b->has_var ? 32 : 0, FUSED, &d);
		if (!d.need_write || nv_write(b, d.var)) {
			memcpy(b->cached, d.masks, 4);
			b->cached_src = d.source;
		} else {
			memcpy(b->cached, d.fallback_masks, 4);
			b->cached_src = d.fallback_source;
		}
		b->inited = 1;
	}
	memcpy(r->masks, b->cached, 4);
	r->src = b->cached_src;
}

/* One power-on: the first init, a hang if the applied map hangs, else user space at `ready`. */
static struct boot do_boot(struct board *b, enum wgpv_cmdline kind, const uint8_t *cmd)
{
	struct boot r;
	struct wgpv_var v;
	uint8_t out[32];

	b->inited = 0;
	hw_init(b, kind, cmd, &r);
	r.hung = wgpv_source_writes_masks(r.src) && in_list((const uint8_t (*)[4])b->hang, b->nhang,
							      r.masks);
	if (r.hung)
		return r;
	/* Each operation reads the variable as it is now (decoded again after every write). */
	if (!b->has_var || wgpv_decode(b->nv, 32, &v) != WGPV_OK)
		return r;
	if (wgpv_op_clear_counter(&v, r.src, out) == WGPV_OK && memcmp(out, b->nv, 32))
		nv_write(b, out);
	if (wgpv_decode(b->nv, 32, &v) != WGPV_OK)
		return r;
	if (!in_list((const uint8_t (*)[4])b->sick, b->nsick, r.masks) &&
	    wgpv_op_promote(&v, r.src, out) == WGPV_OK)
		nv_write(b, out);
	if (wgpv_decode(b->nv, 32, &v) != WGPV_OK)
		return r;
	if (wgpv_op_end_oneshot(&v, r.src, out) == WGPV_OK)
		nv_write(b, out);
	return r;
}

static struct wgpv_var nv_get(struct board *b, const char *tag)
{
	struct wgpv_var v;

	memset(&v, 0, sizeof(v));
	if (!b->has_var || wgpv_decode(b->nv, 32, &v) != WGPV_OK)
		bad(tag, "the board's variable is missing or refused");
	return v;
}

static void board_new(struct board *b, int with_var)
{
	memset(b, 0, sizeof(*b));
	b->board_id = 0x5eed1234u;
	if (with_var) {
		wgpv_op_init(b->board_id, b->nv);
		b->has_var = 1;
	}
}

static void user_set_pending(struct board *b, const uint8_t *m, const char *tag)
{
	struct wgpv_var v = nv_get(b, tag);
	uint8_t out[32];

	if (wgpv_op_set_pending(&v, m, out) != WGPV_OK)
		bad(tag, "set_pending refused");
	else
		nv_write(b, out);
}

static void user_set_oneshot(struct board *b, const uint8_t *m, const char *tag)
{
	struct wgpv_var v = nv_get(b, tag);
	uint8_t out[32];

	if (wgpv_op_set_oneshot(&v, m, out) != WGPV_OK)
		bad(tag, "set_oneshot refused");
	else
		nv_write(b, out);
}

static void want_boot(const char *tag, const char *what, const struct boot *r,
		      enum wgpv_source s, const uint8_t *m, int hung)
{
	if (r->src != s || !eq4(r->masks, m) || r->hung != hung)
		bad(tag, "%s: %s %02x,%02x,%02x,%02x hung %d, want %s %02x,%02x,%02x,%02x hung %d", what,
		    wgpv_source_name(r->src), r->masks[0], r->masks[1], r->masks[2], r->masks[3],
		    r->hung, wgpv_source_name(s), m[0], m[1], m[2], m[3], hung);
}

static void sim_factory_and_promote(void)
{
	struct board b;
	struct boot r;
	struct wgpv_var v;
	int i, w;

	/* No variable: fused, nothing written. */
	board_new(&b, 0);
	r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
	want_boot("sim", "no variable", &r, WGPV_SRC_FUSED, FUSED, 0);
	if (b.has_var || b.writes)
		bad("sim", "no variable: something written");

	/* A factory variable: fused, nothing written at boot. */
	board_new(&b, 1);
	for (i = 0; i < 3; i++) {
		r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
		want_boot("sim", "factory variable", &r, WGPV_SRC_FUSED, FUSED, 0);
	}
	if (b.writes)
		bad("sim", "factory variable: %d writes at boot, want 0", b.writes);

	/* A good pending map: tried, promoted after its health test, then validated boots. */
	user_set_pending(&b, GOOD, "sim");
	r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
	want_boot("sim", "good pending", &r, WGPV_SRC_PENDING, GOOD, 0);
	v = nv_get(&b, "sim");
	if (!eq4(v.validated, GOOD) || v.pending_state || v.counter)
		bad("sim", "good pending not promoted");
	for (i = 0; i < 5; i++) {
		w = b.writes;
		r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
		want_boot("sim", "validated", &r, WGPV_SRC_VALIDATED, GOOD, 0);
		v = nv_get(&b, "sim");
		if (v.counter)
			bad("sim", "validated boot %d: counter %d after ready, want 0", i, v.counter);
		if (b.writes - w != 2)
			bad("sim", "validated boot %d: %d writes, want 2 (raise, clear)", i, b.writes - w);
	}

	/* A pending map that boots but fails its health test: not promoted, dropped next boot. */
	board_new(&b, 1);
	memcpy(b.sick[b.nsick++], OTHER, 4);
	user_set_pending(&b, OTHER, "sim");
	r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
	want_boot("sim", "sick pending", &r, WGPV_SRC_PENDING, OTHER, 0);
	r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
	want_boot("sim", "after a sick pending", &r, WGPV_SRC_FALLBACK_FUSED, FUSED, 0);
	v = nv_get(&b, "sim");
	if (v.pending_state || !eq4(v.validated, (const uint8_t[4]){ 0, 0, 0, 0 }))
		bad("sim", "sick pending: promoted or kept");
}

/* A pending map that hangs at init is applied exactly once (control 1). */
static void sim_pending_hang(void)
{
	struct board b;
	struct boot r;
	struct wgpv_var v;
	int i, applied = 0;
	uint8_t badmap[4] = { 0x17, 0x0f, 0x17, 0x0f };

	board_new(&b, 1);
	user_set_pending(&b, GOOD, "tried");
	do_boot(&b, WGPV_CMD_ABSENT, NULL); /* promoted: validated = GOOD */
	memcpy(b.hang[b.nhang++], badmap, 4);
	user_set_pending(&b, badmap, "tried");
	for (i = 0; i < 4; i++) {
		r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
		if (eq4(r.masks, badmap))
			applied++;
		if (i == 1)
			want_boot("tried", "the boot after the hang", &r, WGPV_SRC_FALLBACK_VALIDATED, GOOD,
				  0);
		if (i >= 2)
			want_boot("tried", "later boots", &r, WGPV_SRC_VALIDATED, GOOD, 0);
	}
	if (applied != 1)
		bad("tried", "a hanging pending map applied %d times, want 1", applied);
	v = nv_get(&b, "tried");
	if (v.pending_state || !eq4(v.validated, GOOD))
		bad("tried", "after the hang: pending %d, validated %02x..", v.pending_state,
		    v.validated[0]);

	/* The same with the fused map validated: the fallback is fallback-fused. */
	board_new(&b, 1);
	memcpy(b.hang[b.nhang++], badmap, 4);
	user_set_pending(&b, badmap, "tried");
	applied = 0;
	for (i = 0; i < 3; i++) {
		r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
		if (eq4(r.masks, badmap))
			applied++;
		if (i == 1)
			want_boot("tried", "fused board after the hang", &r, WGPV_SRC_FALLBACK_FUSED,
				  FUSED, 0);
	}
	if (applied != 1)
		bad("tried", "a hanging pending map on a fused board applied %d times, want 1", applied);

	/* A hanging one-shot count: applied once, the counter untouched by its boots. */
	board_new(&b, 1);
	user_set_pending(&b, GOOD, "tried");
	do_boot(&b, WGPV_CMD_ABSENT, NULL);
	memcpy(b.hang[b.nhang++], badmap, 4);
	v = nv_get(&b, "tried");
	user_set_oneshot(&b, badmap, "tried");
	applied = 0;
	for (i = 0; i < 3; i++) {
		r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
		if (eq4(r.masks, badmap))
			applied++;
		if (i == 0) {
			want_boot("tried", "hanging one-shot", &r, WGPV_SRC_ONESHOT, badmap, 1);
			if (nv_get(&b, "tried").counter != v.counter)
				bad("tried", "a one-shot boot changed the counter");
		}
		if (i == 1)
			want_boot("tried", "after a hanging one-shot", &r, WGPV_SRC_FALLBACK_VALIDATED,
				  GOOD, 0);
	}
	if (applied != 1)
		bad("tried", "a hanging one-shot applied %d times, want 1", applied);
}

/* A good one-shot count: its boot does not raise or clear the counter; ended at `ready`, so the
 * next boot is the map as `validated`, not a fallback. */
static void sim_oneshot(void)
{
	struct board b;
	struct boot r;
	struct wgpv_var v;
	uint8_t out[32];
	const uint8_t thirtytwo[4] = { 0x0f, 0x0f, 0x0f, 0x0f };

	board_new(&b, 1);
	user_set_pending(&b, GOOD, "sim");
	do_boot(&b, WGPV_CMD_ABSENT, NULL);
	/* Leave a counter of 2 (two unconfirmed boots) to see the one-shot does not touch it. */
	v = nv_get(&b, "sim");
	v.counter = 2;
	wgpv_encode(&v, out);
	nv_write(&b, out);
	user_set_oneshot(&b, thirtytwo, "sim");
	r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
	want_boot("sim", "one-shot", &r, WGPV_SRC_ONESHOT, thirtytwo, 0);
	v = nv_get(&b, "sim");
	if (v.counter != 2 || v.oneshot_state != WGPV_NONE || !eq4(v.oneshot, (const uint8_t[4]){ 0, 0, 0, 0 }) ||
	    !eq4(v.validated, GOOD))
		bad("gate", "one-shot boot at ready: counter %d state %d, want 2 and the entry ended",
		    v.counter, v.oneshot_state);
	r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
	want_boot("gate", "after a finished one-shot", &r, WGPV_SRC_VALIDATED, GOOD, 0);
	if (nv_get(&b, "sim").counter != 0)
		bad("sim", "back to the map: counter not cleared");
}

/* A validated map that went bad hangs 3 boots; the 4th runs fused and the variable is demoted
 * (control 2). */
static void sim_validated_hang(void)
{
	struct board b;
	struct boot r;
	struct wgpv_var v;
	int i, applied = 0;

	board_new(&b, 1);
	user_set_pending(&b, GOOD, "demote");
	do_boot(&b, WGPV_CMD_ABSENT, NULL);
	memcpy(b.hang[b.nhang++], GOOD, 4); /* the map went bad */
	for (i = 0; i < 6; i++) {
		r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
		if (eq4(r.masks, GOOD))
			applied++;
		if (i < 3)
			want_boot("demote", "bad validated", &r, WGPV_SRC_VALIDATED, GOOD, 1);
		else if (i == 3)
			want_boot("demote", "4th boot", &r, WGPV_SRC_FALLBACK_FUSED, FUSED, 0);
		else
			want_boot("demote", "after demotion", &r, WGPV_SRC_FUSED, FUSED, 0);
	}
	if (applied != 3)
		bad("demote", "a bad validated map applied %d times, want 3", applied);
	v = nv_get(&b, "demote");
	if (!eq4(v.validated, (const uint8_t[4]){ 0, 0, 0, 0 }) || !(v.flags & WGPV_FLAG_DEMOTED) ||
	    v.counter)
		bad("demote", "variable after demotion: validated %02x.. flags %d counter %d",
		    v.validated[0], v.flags, v.counter);

	/* A new map promoted clears the demotion flag. */
	b.nhang = 0;
	user_set_pending(&b, OTHER, "sim");
	do_boot(&b, WGPV_CMD_ABSENT, NULL);
	v = nv_get(&b, "sim");
	if (!eq4(v.validated, OTHER) || (v.flags & WGPV_FLAG_DEMOTED))
		bad("sim", "promote after a demotion: flags %d", v.flags);
}

/* Writes that fail or are not kept fall back (2A). */
static void sim_write_failures(void)
{
	struct board b;
	struct boot r;
	struct wgpv_var v;
	int unkept;

	for (unkept = 0; unkept <= 1; unkept++) {
		const char *how = unkept ? "unkept" : "failed";
		char what[64];

		/* The tried-write: the pending map is never applied without its mark. */
		board_new(&b, 1);
		user_set_pending(&b, GOOD, "fallback");
		do_boot(&b, WGPV_CMD_ABSENT, NULL);
		user_set_pending(&b, OTHER, "fallback");
		*(unkept ? &b.unkept_writes : &b.fail_writes) = 1;
		r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
		snprintf(what, sizeof(what), "%s tried-write", how);
		want_boot("fallback", what, &r, WGPV_SRC_FALLBACK_FUSED, FUSED, 0);
		v = nv_get(&b, "fallback");
		if (v.pending_state != WGPV_UNTRIED || !eq4(v.validated, GOOD))
			bad("fallback", "%s: the variable changed", what);

		/* The counter raise: the fused map. */
		board_new(&b, 1);
		user_set_pending(&b, GOOD, "fallback");
		do_boot(&b, WGPV_CMD_ABSENT, NULL);
		*(unkept ? &b.unkept_writes : &b.fail_writes) = 1;
		r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
		snprintf(what, sizeof(what), "%s counter raise", how);
		want_boot("fallback", what, &r, WGPV_SRC_FALLBACK_FUSED, FUSED, 0);
		if (nv_get(&b, "fallback").counter != 0)
			bad("fallback", "%s: counter changed", what);
	}
}

/* The rollback's gaps closed by the review of 2026-12-12: a map that was not recorded is never
 * applied, and every boot that runs the validated map counts. */
static void sim_rollback_gaps(void)
{
	struct board b;
	struct boot r;
	struct wgpv_var v;
	uint8_t out[32];
	const uint8_t badmap[4] = { 0x17, 0x0f, 0x17, 0x0f };
	int i, hangs, good;

	/* NVRAM writes that always fail, a pending map set, the validated map gone bad: every boot
	 * runs fused, none hangs. */
	board_new(&b, 1);
	user_set_pending(&b, GOOD, "fallback");
	do_boot(&b, WGPV_CMD_ABSENT, NULL); /* validated = GOOD */
	user_set_pending(&b, OTHER, "fallback");
	memcpy(b.hang[b.nhang++], GOOD, 4);
	b.fail_writes = 1000000;
	for (i = 0; i < 6; i++) {
		r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
		want_boot("fallback", "writes always fail, pending set, validated bad", &r,
			  WGPV_SRC_FALLBACK_FUSED, FUSED, 0);
	}
	/* The same without a pending map (withdrawn while a write worked): the raise fails, fused. */
	v = nv_get(&b, "fallback");
	wgpv_op_cancel_pending(&v, out);
	b.fail_writes = 0;
	nv_write(&b, out);
	b.fail_writes = 1000000;
	for (i = 0; i < 3; i++) {
		r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
		want_boot("fallback", "writes always fail, validated bad", &r, WGPV_SRC_FALLBACK_FUSED,
			  FUSED, 0);
	}

	/* A pending map that hangs, then the validated map gone bad: the drop counts, so the bad
	 * validated map hangs 3 boots in total, then fused and demoted. */
	board_new(&b, 1);
	user_set_pending(&b, GOOD, "demote");
	do_boot(&b, WGPV_CMD_ABSENT, NULL);
	memcpy(b.hang[b.nhang++], GOOD, 4);
	memcpy(b.hang[b.nhang++], badmap, 4);
	user_set_pending(&b, badmap, "demote");
	hangs = good = 0;
	for (i = 0; i < 8; i++) {
		r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
		if (r.hung && eq4(r.masks, GOOD))
			good++;
		hangs += r.hung;
		if (i == 0)
			want_boot("demote", "hanging pending", &r, WGPV_SRC_PENDING, badmap, 1);
		if (i == 1)
			want_boot("demote", "drop, counted", &r, WGPV_SRC_FALLBACK_VALIDATED, GOOD, 1);
		if (i == 4)
			want_boot("demote", "demoted", &r, WGPV_SRC_FALLBACK_FUSED, FUSED, 0);
		if (i > 4)
			want_boot("demote", "after demotion", &r, WGPV_SRC_FUSED, FUSED, 0);
	}
	if (good != 3 || hangs != 4)
		bad("demote", "the bad validated map hung %d boots (want 3), %d hangs in all (want 4)", good,
		    hangs);
	v = nv_get(&b, "demote");
	if (!eq4(v.validated, (const uint8_t[4]){ 0, 0, 0, 0 }) || !(v.flags & WGPV_FLAG_DEMOTED))
		bad("demote", "not demoted after a dropped pending map and 3 hangs");

	/* A one-shot count dropped at counter 2: the drop's boot is the 3rd count, the next demotes. */
	board_new(&b, 1);
	user_set_pending(&b, GOOD, "demote");
	do_boot(&b, WGPV_CMD_ABSENT, NULL);
	v = nv_get(&b, "demote");
	v.counter = 2;
	wgpv_encode(&v, out);
	nv_write(&b, out);
	memcpy(b.hang[b.nhang++], GOOD, 4);
	memcpy(b.hang[b.nhang++], badmap, 4);
	user_set_oneshot(&b, badmap, "demote");
	r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
	want_boot("demote", "hanging one-shot", &r, WGPV_SRC_ONESHOT, badmap, 1);
	r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
	want_boot("demote", "one-shot dropped at counter 2", &r, WGPV_SRC_FALLBACK_VALIDATED, GOOD, 1);
	r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
	want_boot("demote", "after 3 counted boots", &r, WGPV_SRC_FALLBACK_FUSED, FUSED, 0);

	/* A failed demotion write still applies the fused map; the next boot demotes. */
	board_new(&b, 1);
	user_set_pending(&b, GOOD, "demote");
	do_boot(&b, WGPV_CMD_ABSENT, NULL);
	v = nv_get(&b, "demote");
	v.counter = 3;
	wgpv_encode(&v, out);
	nv_write(&b, out);
	memcpy(b.hang[b.nhang++], GOOD, 4);
	b.fail_writes = 1;
	r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
	want_boot("demote", "failed demotion write", &r, WGPV_SRC_FALLBACK_FUSED, FUSED, 0);
	if (nv_get(&b, "demote").counter != 3)
		bad("demote", "a failed demotion write changed the variable");
	r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
	want_boot("demote", "demotion written", &r, WGPV_SRC_FALLBACK_FUSED, FUSED, 0);
	if (!(nv_get(&b, "demote").flags & WGPV_FLAG_DEMOTED))
		bad("demote", "demotion not written on the next boot");

	/* A tried pending map dropped with a failed write: fused, the variable unchanged. */
	board_new(&b, 1);
	user_set_pending(&b, GOOD, "fallback");
	do_boot(&b, WGPV_CMD_ABSENT, NULL);
	memcpy(b.hang[b.nhang++], GOOD, 4);
	memcpy(b.hang[b.nhang++], badmap, 4);
	user_set_pending(&b, badmap, "fallback");
	do_boot(&b, WGPV_CMD_ABSENT, NULL); /* tried, hangs */
	b.fail_writes = 1;
	r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
	want_boot("fallback", "failed drop write", &r, WGPV_SRC_FALLBACK_FUSED, FUSED, 0);
	if (nv_get(&b, "fallback").pending_state != WGPV_TRIED)
		bad("fallback", "a failed drop write changed the variable");

	/* clear_counter after a fallback-validated boot that reached ready. */
	board_new(&b, 1);
	user_set_pending(&b, GOOD, "gate");
	do_boot(&b, WGPV_CMD_ABSENT, NULL);
	memcpy(b.hang[b.nhang++], badmap, 4);
	user_set_pending(&b, badmap, "gate");
	do_boot(&b, WGPV_CMD_ABSENT, NULL);
	r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
	want_boot("gate", "fallback-validated after a hang", &r, WGPV_SRC_FALLBACK_VALIDATED, GOOD, 0);
	if (nv_get(&b, "gate").counter != 0)
		bad("gate", "counter not cleared after a fallback-validated boot");
}

/* The command line's masks and `fused` leave the variable untouched; a later init returns the
 * cached decision and writes nothing. */
static void sim_cmdline_and_cache(void)
{
	struct board b;
	struct boot r, again;
	uint8_t before[32];
	int i, w;

	board_new(&b, 1);
	user_set_pending(&b, GOOD, "cmdline");
	do_boot(&b, WGPV_CMD_ABSENT, NULL);
	user_set_pending(&b, OTHER, "cmdline");
	memcpy(before, b.nv, 32);
	w = b.writes;
	r = do_boot(&b, WGPV_CMD_MASKS, OTHER);
	want_boot("cmdline", "cmdline masks", &r, WGPV_SRC_CMDLINE, OTHER, 0);
	r = do_boot(&b, WGPV_CMD_FUSED, NULL);
	want_boot("cmdline", "cmdline fused", &r, WGPV_SRC_FUSED, FUSED, 0);
	if (memcmp(before, b.nv, 32) || b.writes != w)
		bad("cmdline", "the command line's boots changed the variable");

	/* The cache: a pending boot, then three resets. */
	r = do_boot(&b, WGPV_CMD_ABSENT, NULL);
	want_boot("cache", "pending", &r, WGPV_SRC_PENDING, OTHER, 0);
	memcpy(before, b.nv, 32);
	w = b.writes;
	for (i = 0; i < 3; i++) {
		hw_init(&b, WGPV_CMD_ABSENT, NULL, &again);
		if (again.src != WGPV_SRC_PENDING || !eq4(again.masks, OTHER))
			bad("cache", "a later init returned %s", wgpv_source_name(again.src));
	}
	if (memcmp(before, b.nv, 32) || b.writes != w)
		bad("cache", "a later init wrote the variable");
}

/* Promote and clear gated by the boot's source; pending and one-shot never coexist (control 3). */
static void check_gates(void)
{
	struct wgpv_var v, d;
	uint8_t out[32], none[32], m[4];
	int s;

	zero_var(&v, 3);
	memcpy(v.validated, GOOD, 4);
	memcpy(v.pending, OTHER, 4);
	v.pending_state = WGPV_TRIED;
	v.counter = 1;
	memset(none, 0xAA, 32);
	for (s = 0; s < WGPV_SRC_COUNT; s++) {
		enum wgpv_err r;

		memcpy(out, none, 32);
		r = wgpv_op_clear_counter(&v, (enum wgpv_source)s, out);
		if ((r == WGPV_OK) != (s == WGPV_SRC_VALIDATED || s == WGPV_SRC_FALLBACK_VALIDATED))
			bad("gate", "clear_counter after a %s boot: %s", wgpv_source_name((enum wgpv_source)s),
			    wgpv_err_name(r));
		if (r != WGPV_OK && memcmp(out, none, 32))
			bad("gate", "a refused clear_counter wrote its output");
		if (r == WGPV_OK && (wgpv_decode(out, 32, &d) != WGPV_OK || d.counter))
			bad("gate", "clear_counter did not clear");

		memcpy(out, none, 32);
		r = wgpv_op_promote(&v, (enum wgpv_source)s, out);
		if ((r == WGPV_OK) != (s == WGPV_SRC_PENDING))
			bad("gate", "promote after a %s boot: %s", wgpv_source_name((enum wgpv_source)s),
			    wgpv_err_name(r));
		if (r == WGPV_OK && (wgpv_decode(out, 32, &d) != WGPV_OK || !eq4(d.validated, OTHER) ||
				     d.pending_state || d.counter))
			bad("gate", "promote result wrong");

		/* reject (step 3's check): only after a pending boot; the entry dropped, the
		 * validated map and the counter kept */
		memcpy(out, none, 32);
		r = wgpv_op_reject(&v, (enum wgpv_source)s, out);
		if ((r == WGPV_OK) != (s == WGPV_SRC_PENDING))
			bad("reject", "reject after a %s boot: %s", wgpv_source_name((enum wgpv_source)s),
			    wgpv_err_name(r));
		if (r != WGPV_OK && memcmp(out, none, 32))
			bad("reject", "a refused reject wrote its output");
		if (r == WGPV_OK && (wgpv_decode(out, 32, &d) != WGPV_OK || !eq4(d.validated, GOOD) ||
				     d.pending_state || !eq4(d.pending, (const uint8_t[4]){ 0, 0, 0, 0 }) ||
				     d.counter != 1))
			bad("reject", "reject result wrong");
	}
	/* reject refused for an untried pending map (set again since the boot) and with none set */
	v.pending_state = WGPV_UNTRIED;
	if (wgpv_op_reject(&v, WGPV_SRC_PENDING, out) == WGPV_OK)
		bad("reject", "reject of an untried pending map accepted");
	v.pending_state = WGPV_NONE;
	if (wgpv_op_reject(&v, WGPV_SRC_PENDING, out) == WGPV_OK)
		bad("reject", "reject with no pending map accepted");
	v.pending_state = WGPV_TRIED;
	/* the start after a reject: the validated map as itself, counted */
	if (wgpv_op_reject(&v, WGPV_SRC_PENDING, out) == WGPV_OK) {
		struct wgpv_decision dd;
		static const uint8_t fz[4] = { 0, 0, 0, 0 };

		wgpv_decide(WGPV_CMD_ABSENT, NULL, out, 32, fz, &dd);
		if (dd.source != WGPV_SRC_VALIDATED || !eq4(dd.masks, GOOD))
			bad("reject", "the boot after reject: %s", wgpv_source_name(dd.source));
	}
	/* end_oneshot: only after a oneshot boot, only while the entry is the tried one. */
	zero_var(&v, 3);
	memcpy(v.validated, GOOD, 4);
	memcpy(v.oneshot, OTHER, 4);
	v.oneshot_state = WGPV_TRIED;
	v.counter = 1;
	for (s = 0; s < WGPV_SRC_COUNT; s++) {
		enum wgpv_err r;

		memcpy(out, none, 32);
		r = wgpv_op_end_oneshot(&v, (enum wgpv_source)s, out);
		if ((r == WGPV_OK) != (s == WGPV_SRC_ONESHOT))
			bad("gate", "end_oneshot after a %s boot: %s", wgpv_source_name((enum wgpv_source)s),
			    wgpv_err_name(r));
		if (r != WGPV_OK && memcmp(out, none, 32))
			bad("gate", "a refused end_oneshot wrote its output");
		if (r == WGPV_OK && (wgpv_decode(out, 32, &d) != WGPV_OK || d.oneshot_state ||
				     !eq4(d.oneshot, (const uint8_t[4]){ 0, 0, 0, 0 }) ||
				     !eq4(d.validated, GOOD) || d.counter != 1))
			bad("gate", "end_oneshot result wrong");
	}
	v.oneshot_state = WGPV_UNTRIED;
	if (wgpv_op_end_oneshot(&v, WGPV_SRC_ONESHOT, out) == WGPV_OK)
		bad("gate", "end_oneshot of an untried one-shot accepted");
	v.oneshot_state = WGPV_NONE;
	if (wgpv_op_end_oneshot(&v, WGPV_SRC_ONESHOT, out) == WGPV_OK)
		bad("gate", "end_oneshot with no one-shot set accepted");
	zero_var(&v, 3);
	memcpy(v.validated, GOOD, 4);
	memcpy(v.pending, OTHER, 4);
	v.pending_state = WGPV_TRIED;
	v.counter = 1;

	/* Promote refused when the pending map was set again after the boot tried one. */
	v.pending_state = WGPV_UNTRIED;
	if (wgpv_op_promote(&v, WGPV_SRC_PENDING, out) == WGPV_OK)
		bad("gate", "promote of an untried pending map accepted");

	/* Pending and one-shot never coexist; invalid masks refused. */
	set4(m, 0x1f, 0x00, 0x1f, 0x1f);
	zero_var(&v, 3);
	if (wgpv_op_set_pending(&v, m, out) == WGPV_OK || wgpv_op_set_oneshot(&v, m, out) == WGPV_OK)
		bad("valid", "an invalid map set as pending or one-shot");
	v.oneshot_state = WGPV_UNTRIED;
	memcpy(v.oneshot, GOOD, 4);
	if (wgpv_op_set_pending(&v, OTHER, out) == WGPV_OK)
		bad("gate", "set_pending accepted while a one-shot is set");
	zero_var(&v, 3);
	v.pending_state = WGPV_TRIED;
	memcpy(v.pending, GOOD, 4);
	if (wgpv_op_set_oneshot(&v, OTHER, out) == WGPV_OK)
		bad("gate", "set_oneshot accepted while a pending map is set");
	/* set_pending replaces a tried pending map, untried. */
	if (wgpv_op_set_pending(&v, OTHER, out) != WGPV_OK ||
	    wgpv_decode(out, 32, &d) != WGPV_OK || d.pending_state != WGPV_UNTRIED ||
	    !eq4(d.pending, OTHER))
		bad("gate", "set_pending over a tried map");
	if (wgpv_op_cancel_pending(&v, out) != WGPV_OK || wgpv_decode(out, 32, &d) != WGPV_OK ||
	    d.pending_state || !eq4(d.pending, (const uint8_t[4]){ 0, 0, 0, 0 }))
		bad("gate", "cancel_pending");
	if (wgpv_op_init(0xCAFEu, out) != WGPV_OK || wgpv_decode(out, 32, &d) != WGPV_OK ||
	    d.board_id != 0xCAFEu || d.pending_state || d.oneshot_state || d.counter || d.flags ||
	    !eq4(d.validated, (const uint8_t[4]){ 0, 0, 0, 0 }))
		bad("gate", "init");

	/* restore_factory (step 3): everything back to the fused map, the board id kept; the next
	 * boot is fused with no write. */
	zero_var(&v, 3);
	v.board_id = 0xBEEFu;
	memcpy(v.validated, GOOD, 4);
	memcpy(v.pending, OTHER, 4);
	v.pending_state = WGPV_TRIED;
	v.counter = 2;
	v.flags = WGPV_FLAG_DEMOTED;
	if (wgpv_op_restore_factory(&v, out) != WGPV_OK || wgpv_decode(out, 32, &d) != WGPV_OK ||
	    d.board_id != 0xBEEFu || d.pending_state || d.oneshot_state || d.counter || d.flags ||
	    !eq4(d.validated, (const uint8_t[4]){ 0, 0, 0, 0 }) ||
	    !eq4(d.pending, (const uint8_t[4]){ 0, 0, 0, 0 }))
		bad("restore", "restore_factory with a validated map, a tried pending map, counter 2, demoted");
	else {
		struct wgpv_decision dd;
		static const uint8_t fz[4] = { 0, 0, 0, 0 };

		wgpv_decide(WGPV_CMD_ABSENT, NULL, out, 32, fz, &dd);
		if (dd.source != WGPV_SRC_FUSED || dd.need_write)
			bad("restore", "the boot after restore_factory: %s, write %d", wgpv_source_name(dd.source),
			    dd.need_write);
	}
	v.pending_state = WGPV_UNTRIED;
	if (wgpv_op_restore_factory(&v, out) != WGPV_OK || wgpv_decode(out, 32, &d) != WGPV_OK ||
	    d.pending_state || !eq4(d.pending, (const uint8_t[4]){ 0, 0, 0, 0 }))
		bad("restore", "restore_factory with an untried pending map");

	/* User space after a cmdline boot (the proposal's control): the counter left alone. */
	{
		struct board b;
		struct wgpv_var after;

		board_new(&b, 1);
		user_set_pending(&b, GOOD, "gate");
		do_boot(&b, WGPV_CMD_ABSENT, NULL);
		after = nv_get(&b, "gate");
		after.counter = 2;
		wgpv_encode(&after, out);
		nv_write(&b, out);
		do_boot(&b, WGPV_CMD_MASKS, OTHER);
		if (nv_get(&b, "gate").counter != 2)
			bad("gate", "a cmdline boot's user space cleared the counter");
	}
}

int main(void)
{
	printf("[wgp_var] mutation %d\n", WGPV_MUTATION);
	check_crc_and_layout();
	check_validity();
	check_decode_masks();
	check_decode_refusals();
	check_decide();
	check_gates();
	sim_factory_and_promote();
	sim_pending_hang();
	sim_oneshot();
	sim_validated_hang();
	sim_write_failures();
	sim_rollback_gaps();
	sim_cmdline_and_cache();
	if (g_bad) {
		printf("[wgp_var] FAIL: %d bad line(s)\n", g_bad);
		return 1;
	}
	printf("[wgp_var] PASS: layout, CRC, validity (37^4 sets), decoder (3 x 33^4 sets, every refusal, "
	       "256 bit flips), every decision branch, gates, simulated boots\n");
	return 0;
}
