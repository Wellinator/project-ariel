// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the offline check of pixel_pipe_stat_test (CPU only, `make -C tests/graphics check`).
 *
 *   pixel_pipe_stat_check TRI_Z_VS.asb TRI_FS.asb
 *
 * 1. the packet words against words worked out by hand from the sources in pixel_pipe_stat.h, and
 *    against the library's own writers, linked from system/libs: ariel_agc_pixel_pipe_stat()
 *    (agc_submit.c, the control word of every title's preamble) and sceAgcDcbEventWrite(0x39) (agc_cb.c);
 * 2. the draws: every pixel center of the scissor is inside the triangle (tri_ref.h), none on an edge;
 * 3. every recorded case, packet by packet: the events, the clear and their order around the draw, their addresses,
 *    DB_COUNT_CONTROL at the draw, no shadow enable in CONTEXT_CONTROL, no compute dispatch;
 * 4. the checker on made-up results, good and defective;
 * 5. what each case accepts of them, which decides the exit code and whether a second submission is sent.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/shader.h"
#include "pixel_pipe_stat.h"
#include "process.h"            /* system/libs */
#include "tri_ref.h"

/* system/libs/agc_private.h and agc_cb.c, which declares its own buffer structure: the layout its
 * _Static_asserts give (callback at 0x20, reserved_dw at 0x30) */
bool ariel_agc_pixel_pipe_stat(struct ariel_cmdbuf *cb, uint32_t rb_mask);
struct agc_cb {
	uint32_t *bottom, *top, *cursor_up, *cursor_down;
	bool (*callback)(struct agc_cb *cb, uint32_t dwords, void *user_data);
	void *user_data;
	uint32_t reserved_dw;
};
uint32_t *sceAgcDcbEventWrite(struct agc_cb *buf, uint8_t eventType, const volatile void *address);
/* what the two writers refer to (as system/test_agc_cb.c) */
struct ariel_process g_ariel;
void ariel_stop(const char *why)
{
	printf("[FAIL] a library writer stopped: %s\n", why);
	exit(1);
}

static unsigned g_ok, g_bad;
static void check(bool ok, const char *what)
{
	printf("%s %s\n", ok ? "[ok]  " : "[FAIL]", what);
	ok ? g_ok++ : g_bad++;
}

static uint32_t g_buf[4096];
static void begin(struct ariel_cmdbuf *cb)
{
	const struct ariel_alloc a = { .va = 0x100000000ull, .cpu = g_buf, .size = sizeof g_buf };
	memset(g_buf, 0xEE, sizeof g_buf);
	ariel_cmd_begin(cb, &a);
}

/* ---- 1. the words ---- */
#define RES_VA  0x0000012345678000ull
static bool words(const char *what, const uint32_t *got, const uint32_t want[4])
{
	printf("[words] %-24s %08x %08x %08x %08x\n", what, got[0], got[1], got[2], got[3]);
	return !memcmp(got, want, 16);
}

static void test_words(void)
{
	/* 0xc0024600: type 3, opcode 0x46, 4 dwords. 0x07fffc00 = 2 << 9 | 0xffff << 11 */
	static const uint32_t ctl[4] = { 0xC0024600u, 0x138u, 0x07FFFC00u, 0 };
	static const uint32_t dump[4] = { 0xC0024600u, 0x139u, 0x45678000u, 0x123u };
	static const uint32_t zpass[4] = { 0xC0024600u, 0x115u, 0x45678000u, 0x123u };
	struct ariel_cmdbuf cb;
	uint32_t lib[8];
	begin(&cb);
	check(pps_control(&cb, 0xFFFFu) && cb.cdw == 4 && words("STAT_CONTROL, test", g_buf, ctl), "the control packet's 4 dwords");
	begin(&cb);
	check(pps_event(&cb, PPS_STAT_DUMP, RES_VA) && cb.cdw == 4 && words("STAT_DUMP, test", g_buf, dump), "the dump packet's 4 dwords");
	begin(&cb);
	check(pps_event(&cb, PPS_ZPASS_DONE, RES_VA) && cb.cdw == 4 && words("ZPASS_DONE, test", g_buf, zpass), "ZPASS_DONE's 4 dwords");
	begin(&cb);
	check(ariel_agc_pixel_pipe_stat(&cb, 0xFFFFu) && cb.cdw == 4 && words("STAT_CONTROL, library", g_buf, ctl),
	      "the library's control packet is the test's");
	memset(lib, 0xEE, sizeof lib);
	struct agc_cb a = { .bottom = lib, .top = lib + 8, .cursor_up = lib, .cursor_down = lib + 8 };
	uint32_t *p = sceAgcDcbEventWrite(&a, 0x39, (void *)(uintptr_t)RES_VA);
	check(p == lib && a.cursor_up == lib + 4 && words("STAT_DUMP, library", lib, dump), "the library's dump packet is the test's");
	begin(&cb);
	pps_control(&cb, 0x7FFFu);
	check(memcmp(g_buf, ctl, 16) != 0, "control: a backend less is another word");
	check(PPS_COUNT_CONTROL == (1u << 1 | 1u << 2 | 1u << 8 | 1u << 24 | 1u << 28), "DB_COUNT_CONTROL: RADV's precise query on GFX10");
	check(PPS_COUNT_CONTROL_TITLE == (PPS_COUNT_CONTROL & ~(1u << 2)),
	      "DB_COUNT_CONTROL of the titles: the same less DISABLE_CONSERVATIVE_ZPASS_COUNTS");
}

/* ---- 2. the draw ---- */
static void test_geometry(void)
{
	static const struct {
		enum pps_draw d;
		uint64_t n;
		const char *what;
	} k[] = {
		{ PPS_DRAW_FULL, 215040u, "the draw covers exactly 215040 pixels, none near an edge" },
		{ PPS_DRAW_EDGE, 206664u, "the unaligned draw covers exactly 206664 pixels, none near an edge" },
	};
	for (unsigned i = 0; i < 2; i++) {
		const struct pps_rect r = pps_rect(k[i].d);
		struct tri_ref t;
		uint64_t in = 0;
		bool ok = !tri_ref_init(&t, k_pps_tri, PPS_W, PPS_H);
		for (unsigned y = r.y; ok && y < r.y + r.h; y++)
			for (unsigned x = r.x; x < r.x + r.w; x++)
				in += tri_ref_classify(&t, x + 0.5, y + 0.5) == TRI_IN;
		check(ok && in == k[i].n && in == pps_samples(k[i].d) && in == pps_asked(k[i].d) && r.x + r.w <= PPS_W &&
		      r.y + r.h <= PPS_H, k[i].what);
	}
	const struct pps_rect e = pps_rect(PPS_DRAW_EDGE);
	check(e.x & e.y & (e.x + e.w) & (e.y + e.h) & 1u, "its four edges are on odd pixels");
}

/* ---- 3. the recorded cases ---- */
enum { EV_CTL = 1, EV_DUMP0, EV_DUMP8, EV_Z0, EV_Z8, EV_DRAW, EV_CLEAR, EV_STATE /* CLEAR_STATE */ };
struct walk {
	unsigned n, ev[16], bad;
	unsigned dma;                   /* DMA_DATA packets: fills */
	uint32_t count_control;         /* DB_COUNT_CONTROL at the draw */
};

static void walk_ib(const uint32_t *p, unsigned dw, uint64_t res, struct walk *w)
{
	uint32_t cc = 0xFFFFFFFFu;
	memset(w, 0, sizeof *w);
	for (unsigned i = 0; i < dw;) {
		const uint32_t h = p[i];
		const unsigned op = h >> 8 & 0xFFu, n = (h >> 16 & 0x3FFFu) + 1u;        /* body dwords */
		const uint32_t *b = p + i + 1;
		if (h >> 30 != 3u || i + 1 + n > dw) {
			w->bad++;
			return;
		}
		unsigned ev = 0;
		w->dma += op == PM4_OP_DMA_DATA;
		if (op == PM4_OP_CONTEXT_CONTROL)
			w->bad += n != 2 || b[0] != CONTEXT_CONTROL_UPDATE || b[1] != CONTEXT_CONTROL_UPDATE;
		else if (op == 0x15u || op == 0x16u)    /* DISPATCH_DIRECT / _INDIRECT (sid.h) */
			w->bad++;
		else if (op == PM4_OP_CLEAR_STATE)
			ev = EV_STATE;
		else if (op == PM4_OP_SET_CONTEXT_REG) {
			const unsigned first = b[0] & 0xFFFFu, at = (PPS_R_DB_COUNT_CONTROL - ARIEL_CONTEXT_REG_BASE) / 4;
			if (at >= first && at < first + n - 1)
				cc = b[1 + at - first];
		} else if (op == PM4_OP_DRAW_INDEX_AUTO) {
			ev = EV_DRAW;
			w->count_control = cc;
		} else if (op == PPS_OP_EVENT_WRITE && n == 3) {
			const uint64_t v = (uint64_t)b[1] | (uint64_t)b[2] << 32;
			if (b[0] == 0x138u && v == 0x07FFFC00u)
				ev = EV_CTL;
			else if ((b[0] == 0x139u || b[0] == 0x115u) && (v == res || v == res + 8))
				ev = (b[0] == 0x139u ? EV_DUMP0 : EV_Z0) + (v != res);
			else
				w->bad++;
		}
		else if (op == PM4_OP_DMA_DATA && n == 6 && ((uint64_t)b[3] | (uint64_t)b[4] << 32) == res)
			ev = b[1] == 0 && (b[5] & 0x3FFFFFFu) == PPS_BYTES ? EV_CLEAR : 0;      /* BYTE_COUNT [25:0] */
		if (ev && w->n < 16)
			w->ev[w->n++] = ev;
		i += 1 + n;
	}
}

static size_t read_file(const char *path, void *buf, size_t max)
{
	FILE *f = fopen(path, "rb");
	size_t n = f ? fread(buf, 1, max, f) : 0;
	if (f)
		fclose(f);
	return n;
}

static void test_cases(const char *vs_path, const char *ps_path)
{
	static uint32_t vb[4096], pb[4096];
	char err[256] = "";
	struct ariel_shader_blob v, p;
	struct ariel_vs vs;
	struct ariel_ps ps;
	struct ariel_color_target rt;
	struct ariel_depth_target dt;
	/* the BC-250: 2 SE x 2 SA, 24 CUs, 6 per SA, 16 backends, 1024 parameter lines */
	const struct ariel_gfx_device g = { 2, 2, 24, 6, 16, 1024 };
	const struct ariel_color_target_desc rd = { .va = 0x100100000ull, .width = PPS_W, .height = PPS_H,
						    .format = ARIEL_COLOR_R8G8B8A8_UNORM };
	const struct ariel_depth_target_desc zd = { .va = 0x100200000ull, .width = PPS_W, .height = PPS_H,
						    .format = ARIEL_DEPTH_D32_FLOAT, .htile = ARIEL_HTILE_NONE };
	size_t vn = read_file(vs_path, vb, sizeof vb), pn = read_file(ps_path, pb, sizeof pb);
	const bool ok = vn && pn && !ariel_shader_blob_parse(vb, vn, &v, err, sizeof err) &&
			!ariel_shader_blob_parse(pb, pn, &p, err, sizeof err) &&
			!ariel_vs_init(&vs, &g, &v.gfx, 0x100300000ull, err, sizeof err) &&
			!ariel_ps_init(&ps, &p.gfx, 0x100310000ull, err, sizeof err) &&
			!ariel_color_target_init(&rt, &rd, err, sizeof err) && !ariel_depth_target_init(&dt, &zd, err, sizeof err);
	check(ok, "shaders and targets");
	if (!ok) {
		printf("       %s\n", err);
		return;
	}
	const struct pps_scene s = { .g = &g, .vs = &vs, .ps = &ps, .rt = &rt, .dt = &dt, .color_va = rd.va,
				     .area_va = 0x100400000ull, .rb_mask = 0xFFFFu, .fill = 0 };
	static const struct {
		const char *what;
		enum pps_case c;
		enum pps_draw d;
		unsigned n, ev[7];
	} k[] = {
		{ "control: the control word alone", PPS_CONTROL, PPS_DRAW_FULL, 1,
		  { EV_CTL } },
		{ "dump: control, clear, dump, draw, dump + 8", PPS_DUMP, PPS_DRAW_FULL, 6,
		  { EV_STATE, EV_CTL, EV_CLEAR, EV_DUMP0, EV_DRAW, EV_DUMP8 } },
		{ "dump, half", PPS_DUMP, PPS_DRAW_HALF, 6,
		  { EV_STATE, EV_CTL, EV_CLEAR, EV_DUMP0, EV_DRAW, EV_DUMP8 } },
		{ "dump, depth-fail", PPS_DUMP, PPS_DRAW_FAIL, 6,
		  { EV_STATE, EV_CTL, EV_CLEAR, EV_DUMP0, EV_DRAW, EV_DUMP8 } },
		{ "dump, no-dump: control, clear and draw only", PPS_DUMP, PPS_DRAW_NO_DUMP, 4,
		  { EV_STATE, EV_CTL, EV_CLEAR, EV_DRAW } },
		{ "no-control: dump without the control word", PPS_DUMP_NO_CONTROL, PPS_DRAW_FULL, 5,
		  { EV_STATE, EV_CLEAR, EV_DUMP0, EV_DRAW, EV_DUMP8 } },
		{ "edge: dump, the unaligned rectangle", PPS_DUMP, PPS_DRAW_EDGE, 6,
		  { EV_STATE, EV_CTL, EV_CLEAR, EV_DUMP0, EV_DRAW, EV_DUMP8 } },
		{ "edge-title: the same, the titles' DB_COUNT_CONTROL", PPS_DUMP_TITLE_COUNT, PPS_DRAW_EDGE, 6,
		  { EV_STATE, EV_CTL, EV_CLEAR, EV_DUMP0, EV_DRAW, EV_DUMP8 } },
		{ "dump-twice: a second control word before dump + 8", PPS_DUMP_TWICE, PPS_DRAW_FULL, 7,
		  { EV_STATE, EV_CTL, EV_CLEAR, EV_DUMP0, EV_DRAW, EV_CTL, EV_DUMP8 } },
		{ "two-submissions, first: no last dump", PPS_BEGIN, PPS_DRAW_FULL, 5,
		  { EV_STATE, EV_CTL, EV_CLEAR, EV_DUMP0, EV_DRAW } },
		{ "two-submissions, second: CLEAR_STATE, control, dump + 8; no fill, no draw", PPS_END, PPS_DRAW_FULL, 3,
		  { EV_STATE, EV_CTL, EV_DUMP8 } },
		{ "zpass-first: no control word", PPS_ZPASS, PPS_DRAW_FULL, 5,
		  { EV_STATE, EV_CLEAR, EV_Z0, EV_DRAW, EV_Z8 } },
		{ "zpass, second submission: after a control word", PPS_CONTROL_ZPASS, PPS_DRAW_FULL, 6,
		  { EV_STATE, EV_CTL, EV_CLEAR, EV_Z0, EV_DRAW, EV_Z8 } },
	};
	for (unsigned i = 0; i < sizeof k / sizeof k[0]; i++) {
		struct ariel_cmdbuf cb;
		struct walk w;
		begin(&cb);
		const bool rec = pps_record(&cb, &s, k[i].c, k[i].d);
		walk_ib(g_buf, cb.cdw, s.area_va + PPS_RES_OFF, &w);
		printf("[ib]    %u dwords, DB_COUNT_CONTROL at the draw 0x%08x\n", cb.cdw, w.count_control);
		const bool draws = k[i].c != PPS_CONTROL && k[i].c != PPS_END;
		const uint32_t cc = !draws ? 0 : k[i].c == PPS_DUMP_TITLE_COUNT ? 0x11000102u : 0x11000106u;
		check(rec && !w.bad && w.n == k[i].n && !memcmp(w.ev, k[i].ev, w.n * sizeof w.ev[0]) &&
		      w.count_control == cc && (w.dma != 0) == draws, k[i].what);
	}
	/* control of the walk: a shadow enable planted in CONTEXT_CONTROL (never sent to a GPU) is seen */
	struct ariel_cmdbuf cb;
	struct walk w;
	begin(&cb);
	pps_record(&cb, &s, PPS_DUMP, PPS_DRAW_FULL);
	bool planted = false;
	for (unsigned i = 0; i + 2 < cb.cdw && !planted; i += 2u + (g_buf[i] >> 16 & 0x3FFFu))
		if ((g_buf[i] >> 8 & 0xFFu) == PM4_OP_CONTEXT_CONTROL)
			g_buf[i + 2] |= 1u, planted = true;
	walk_ib(g_buf, cb.cdw, s.area_va + PPS_RES_OFF, &w);
	check(planted && w.bad, "control: a shadow enable in CONTEXT_CONTROL is seen");
}

/* ---- 4. the checker ---- */
static uint32_t g_area[PPS_AREA_BYTES / 4];
static uint64_t *word(unsigned k) { return (uint64_t *)(void *)(g_area + PPS_RES_OFF / 4) + k; }

/* what pps_record() leaves before the first dump: guards, 256 cleared bytes */
static void cleared(void)
{
	for (unsigned i = 0; i < PPS_AREA_BYTES / 4; i++)
		g_area[i] = PPS_GUARD;
	memset(word(0), 0, PPS_BYTES);
}
/* a good result of `total` samples, spread unevenly, on counters that did not start at 0 */
static void good(uint64_t total)
{
	cleared();
	uint64_t left = total;
	for (unsigned b = 0; b < PPS_RBS; b++) {
		const uint64_t n = b == PPS_RBS - 1 ? left : total / 32 + (total ? b : 0), at = 1000003ull * (b + 1);
		*word(2 * b) = PPS_READY | at;
		*word(2 * b + 1) = PPS_READY | (at + n);
		left -= n;
	}
}
static bool is(uint64_t want, enum pps_verdict v, uint64_t sum)
{
	struct pps_result r;
	const enum pps_verdict got = pps_check(g_area, want, &r);
	printf("[chk]   %u ready, sum %lld: %s\n", r.nready, (long long)r.sum, k_pps_verdict[got]);
	return got == v && r.sum == sum;
}

static void test_checker(void)
{
	const uint64_t all = PPS_SAMPLES;
	good(all);
	check(is(all, PPS_OK, all), "a good result passes");
	cleared();
	check(is(all, PPS_NOT_READY, 0), "control: the untouched, cleared buffer is refused");
	check(is(0, PPS_NOT_READY, 0), "control: and also when 0 samples are asked for");
	good(all / 2);
	check(is(all, PPS_WRONG_COUNT, all / 2), "control: half the samples are refused");
	good(0);
	check(is(all, PPS_WRONG_COUNT, 0), "control: no samples, every word written, are refused");
	check(is(0, PPS_OK, 0), "0 samples pass where 0 are asked for");
	good(all);
	*word(2 * PPS_RBS - 1) += 1;
	check(is(all, PPS_WRONG_COUNT, all + 1), "control: one sample too many is refused");
	unsigned seen = 0;
	for (unsigned k = 0; k < PPS_WORDS; k++) {
		struct pps_result r;
		good(all);
		*word(k) &= ~PPS_READY;
		seen += pps_check(g_area, all, &r) == PPS_NOT_READY && r.ready == ~(1u << k);
	}
	check(seen == PPS_WORDS, "control: bit 63 missing in any one of the 32 words is refused");
	good(all);
	*word(0) += 500, *word(1) -= all / 32 + 500;    /* backend 0: its end 500 + 500 below its begin */
	*word(3) += all / 32 + 1000;                    /* the total kept by backend 1 */
	check(is(all, PPS_WRONG_COUNT, all), "control: an end below its begin is refused though the sum is right");
	good(all);
	g_area[(PPS_RES_OFF + PPS_BYTES) / 4] = 0;
	check(is(all, PPS_GUARD_CHANGED, all), "control: a dword written after the 256 bytes is refused");
	good(all);
	g_area[PPS_RES_OFF / 4 - 1] = 0;
	check(is(all, PPS_GUARD_CHANGED, all), "control: a dword written before them is refused");
}

/* ---- 5. what a case accepts, on the buffers a submission could leave ---- */
static bool accepts(enum pps_case c, enum pps_draw d)
{
	struct pps_result r;
	const enum pps_verdict v = pps_check(g_area, pps_asked(d), &r);
	return pps_accept(c, d, v, &r);
}

static void test_accept(void)
{
	const uint64_t e = PPS_EDGE_SAMPLES;
	good(e);
	check(accepts(PPS_DUMP, PPS_DRAW_EDGE) && accepts(PPS_DUMP_TITLE_COUNT, PPS_DRAW_EDGE), "edge, edge-title: the exact count passes");
	good(e + 64);
	check(!accepts(PPS_DUMP, PPS_DRAW_EDGE) && accepts(PPS_DUMP_TITLE_COUNT, PPS_DRAW_EDGE),
	      "64 samples more: edge refuses, edge-title records");
	good(e - 64);
	check(!accepts(PPS_DUMP, PPS_DRAW_EDGE) && accepts(PPS_DUMP_TITLE_COUNT, PPS_DRAW_EDGE),
	      "64 samples less: edge refuses, edge-title records");
	good(0);
	check(!accepts(PPS_DUMP_TITLE_COUNT, PPS_DRAW_EDGE), "control: edge-title refuses 0");
	good(e);
	*word(5) &= ~PPS_READY;
	check(!accepts(PPS_DUMP_TITLE_COUNT, PPS_DRAW_EDGE), "control: edge-title refuses a word not written");
	good(e);
	g_area[(PPS_RES_OFF + PPS_BYTES) / 4] = 0;
	check(!accepts(PPS_DUMP_TITLE_COUNT, PPS_DRAW_EDGE) && accepts(PPS_DUMP_NO_CONTROL, PPS_DRAW_FULL),
	      "a write past the 256 bytes: edge-title refuses, no-control records");
	good(PPS_SAMPLES);
	check(accepts(PPS_END, PPS_DRAW_FULL) && !accepts(PPS_BEGIN, PPS_DRAW_FULL),
	      "two-submissions: begins and ends pass the second, not the first");
	for (unsigned b = 0; b < PPS_RBS; b++)
		*word(2 * b + 1) = 0;
	check(accepts(PPS_BEGIN, PPS_DRAW_FULL) && !accepts(PPS_END, PPS_DRAW_FULL),
	      "two-submissions: begins alone pass the first, not the second");
	*word(6) = 0;
	check(!accepts(PPS_BEGIN, PPS_DRAW_FULL), "control: a begin not written stops after the first");
	good(PPS_SAMPLES);
	check(accepts(PPS_ZPASS, PPS_DRAW_FULL), "zpass: the exact count goes on to the second submission");
	*word(1) += 1;
	check(!accepts(PPS_ZPASS, PPS_DRAW_FULL), "control: zpass, a wrong count stops after the first");
	good(PPS_SAMPLES);
	g_area[0] = 0;
	check(!accepts(PPS_ZPASS, PPS_DRAW_FULL), "control: zpass, a changed guard stops after the first");
	good(PPS_SAMPLES / 2);
	check(accepts(PPS_DUMP, PPS_DRAW_HALF) && !accepts(PPS_DUMP, PPS_DRAW_FAIL) && !accepts(PPS_DUMP, PPS_DRAW_FULL),
	      "half the count: accepted for --control half only");
	cleared();
	check(accepts(PPS_DUMP, PPS_DRAW_NO_DUMP) && !accepts(PPS_DUMP, PPS_DRAW_FULL),
	      "nothing written: accepted for --control no-dump only");
}

int main(int argc, char **argv)
{
	if (argc != 3) {
		printf("usage: %s TRI_Z_VS.asb TRI_FS.asb\n", argv[0]);
		return 1;
	}
	test_words();
	test_geometry();
	test_cases(argv[1], argv[2]);
	test_checker();
	test_accept();
	printf("[end] %u checks passed, %u failed\n", g_ok, g_bad);
	return g_bad != 0;
}
