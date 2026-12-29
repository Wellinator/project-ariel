// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the offline check of nolane_test (CPU only, `make -C tests/graphics check`).
 *
 *   nolane_check TRI_UV_VS.asb NOLANE_DIR        (in tests/graphics: the form's blobs are read from here)
 *
 * 1. the shape every pixel shader must have before nolane_test submits it (nl_code_bad()), and that it refuses
 *    each defect that would leave a path without its export;
 * 2. the draws: which columns the shaders kill, computed in FP32 as they do, against nl_drawn();
 * 3. every form and draw as recorded: the registers at each draw against the form's table, the draws, no
 *    dispatch, no shadow enable; the draw with five targets against RADV's command buffer for the same draw
 *    (nolane/radv_mrt5_*.hex, nolane/radv_ref.sh), every context register, each difference named;
 * 4. the checker, on made-up memory, good and defective.
 * Exit codes: 0 ok, 1 files, 3 a check failed.
 */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/shader.h"
#include "kernel/clearstate_defs.h"
#include "kernel/clearstate_gfx10.h"
#include "nolane/nolane.h"

#define R_SPI_SHADER_COL_FORMAT 0x28714u        /* gfx10.json; draw.h writes it after SPI_SHADER_Z_FORMAT */

static unsigned g_ok, g_bad;
static void check(bool ok, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	printf(ok ? "[ok]   " : "[FAIL] ");
	vprintf(fmt, ap);
	printf("\n");
	va_end(ap);
	ok ? g_ok++ : g_bad++;
}

static size_t read_file(const char *path, void *buf, size_t max)
{
	FILE *f = fopen(path, "rb");
	size_t n = f ? fread(buf, 1, max, f) : 0;
	if (f)
		fclose(f);
	else
		perror(path);
	return n;
}

static const char *base_name(const char *p)
{
	const char *s = strrchr(p, '/');
	return s ? s + 1 : p;
}

/* ---- 1. the shaders ---- */
static bool refused(const uint32_t *c, unsigned n, const struct nl_form *f, unsigned at, uint32_t v)
{
	uint32_t m[256];
	memcpy(m, c, n * 4);
	m[at] = v;
	return nl_code_bad(m, n, f) != NULL;
}

static void test_shape(const struct nl_form *f, const uint32_t *c, unsigned n)
{
	const char *why = nl_code_bad(c, n, f);
	check(!why, "%s: %u dwords, two paths, each ends right after an export with done%s%s", f->name, n, why ? ": " : "", why ? why : "");
	if (why || n > 256)
		return;
	unsigned br = 0;
	while (c[br] >> 16 != NL_S_CBRANCH_SCC0)
		br++;
	const unsigned e0 = n - 5;      /* the first s_endpgm */
	unsigned seen = 0;
	seen += refused(c, n, f, n - 3, c[n - 3] & ~(1u << 11));        /* the no-lane export without done */
	seen += refused(c, n, f, n - 3, 0xBF800000u);                   /* or not there (s_nop) */
	seen += refused(c, n, f, e0 - 2, c[e0 - 2] & ~(1u << 11));      /* the live one without done */
	seen += refused(c, n, f, br, c[br] + 1);                        /* the branch one dword off */
	seen += refused(c, n, f, br, c[br] + 3);                        /* the branch over the export */
	seen += refused(c, n, f, br, c[br] - 1);                        /* the branch to the first s_endpgm */
	seen += refused(c, n, f, br, (c[br] & 0xFFFFu) | 0xBF880000u);  /* s_cbranch_execz, SOPP op 8 */
	seen += refused(c, n, f, 2, NL_S_ENDPGM);                       /* one more s_endpgm */
	seen += nl_code_bad(c, n - 1, f) != NULL;                       /* the last s_endpgm cut off */
	check(seen == 9, "%s: control: %u of 9 planted defects refused", f->name, seen);
	/* where the first export has VM and the last done, as the title's */
	unsigned vm = 0, exps = 0, first = 0;
	for (unsigned i = br + 1; i < e0; i++)
		if (c[i] >> 26 == 0x3Eu) {
			if (!exps++)
				first = c[i];
			vm += c[i] >> 12 & 1u;
			i++;
		}
	check(exps == f->mrts + (f->z_format != 0) && vm == 1 && (first >> 12 & 1u) &&
	      (f->end_exp == 0xF8001890u || (first >> 4 & 0x3Fu) == (f->end_exp >> 4 & 0x3Fu)),
	      "%s: %u exports on the live path, VM on the first, whose target is the no-lane export's", f->name, exps);
}

/* ---- 2. the kill ---- */
static void test_kill(void)
{
	for (int d = 0; d < NL_MANY; d++) {
		unsigned bad = 0;
		float near = 1.0f;
		for (unsigned x = NL_X; x < NL_X + NL_RW; x++) {
			const float b = ((float)x + 0.5f) / 1024.0f, v = b * k_nl_args[d].scale, fr = v - floorf(v);
			const bool drawn = !(k_nl_args[d].threshold > fr);
			bad += drawn != nl_drawn((enum nl_draw)d, x, NL_Y);
			/* the distance to a change, in units of attr0.y */
			const float e = fmin(fabsf(k_nl_args[d].threshold - fr), fmin(fr, 1.0f - fr)) / k_nl_args[d].scale;
			if (d == NL_SPLIT || d == NL_QUADS)
				near = e < near ? e : near;
		}
		check(!bad && near >= 1.0f / 2048.0f, "draw %s: the shader's arithmetic kills nl_drawn()'s columns%s", k_nl_draw[d],
		      d == NL_SPLIT || d == NL_QUADS ? ", none nearer than 2^-11" : "");
	}
}

/* ---- 3. the recordings ---- */
#define N_REG   1024u
struct state {
	uint32_t ctx[N_REG], sh[N_REG];
	bool have[N_REG];               /* context: known (cleared or written) */
	unsigned draws, bad;
	uint32_t at_draw[2];            /* the threshold in SPI_SHADER_USER_DATA_PS_1 at the first and the last draw */
	uint32_t first[N_REG];          /* the context at the first draw */
};

static void replay(struct state *s, const uint32_t *p, unsigned dw)
{
	for (unsigned i = 0; i < dw;) {
		const unsigned op = p[i] >> 8 & 0xFFu, n = (p[i] >> 16 & 0x3FFFu) + 1u;
		const uint32_t *b = p + i + 1;
		if (p[i] >> 30 != 3u || i + 1 + n > dw) {
			s->bad++;
			return;
		}
		if (op == PM4_OP_CONTEXT_CONTROL)       /* update bits only: a shadow enable froze the board */
			s->bad += n != 2 || b[0] != CONTEXT_CONTROL_UPDATE || b[1] != CONTEXT_CONTROL_UPDATE;
		else if (op == 0x15u || op == 0x16u)    /* DISPATCH_DIRECT / _INDIRECT (sid.h) */
			s->bad++;
		else if (op == PM4_OP_CLEAR_STATE) {
			for (const struct cs_section_def *c = gfx10_cs_data; c->section; c++)
				for (const struct cs_extent_def *e = c->section; e->extent; e++)
					for (unsigned k = 0; k < e->reg_count && e->reg_index - 0xA000u + k < N_REG; k++) {
						s->ctx[e->reg_index - 0xA000u + k] = e->extent[k];
						s->have[e->reg_index - 0xA000u + k] = true;
					}
		} else if (op == PM4_OP_SET_CONTEXT_REG || op == PM4_OP_SET_SH_REG) {
			for (unsigned k = 0; k + 1 < n; k++) {
				const unsigned at = (b[0] & 0xFFFFu) + k;
				if (at >= N_REG) {
					s->bad++;
					break;
				}
				(op == PM4_OP_SET_SH_REG ? s->sh : s->ctx)[at] = b[1 + k];
				if (op == PM4_OP_SET_CONTEXT_REG)
					s->have[at] = true;
			}
		} else if (op == PM4_OP_DRAW_INDEX_AUTO) {
			const uint32_t t = s->sh[(R_SPI_SHADER_USER_DATA_PS_0 + 4 - 0xB000u) / 4];
			if (!s->draws++) {
				s->at_draw[0] = t;
				memcpy(s->first, s->ctx, sizeof s->first);
			}
			s->at_draw[1] = t;
			s->bad += b[0] != 3;
		}
		i += 1 + n;
	}
}
static uint32_t ctx(const struct state *s, uint32_t reg) { return s->ctx[(reg - ARIEL_CONTEXT_REG_BASE) / 4]; }

/* The context registers where nolane_test may differ from RADV, and why. Everything else must be equal. */
static const char *allowed(uint32_t reg, uint32_t radv, uint32_t ours)
{
	for (unsigned t = 0; t < NL_TARGETS; t++)
		if (reg == R_CB_COLOR0_BASE + 0x3C * t || reg == R_CB_COLOR0_BASE + 0x3C * t + 0x1C ||
		    reg == R_CB_COLOR0_BASE + 0x3C * t + 0x24 || reg == R_CB_COLOR0_BASE_EXT + 4 * t ||
		    reg == R_CB_COLOR0_CMASK_BASE_EXT + 4 * t || reg == R_CB_COLOR0_FMASK_BASE_EXT + 4 * t)
			return "an address (checked against the targets' own)";
	if ((reg >= 0x28048u && reg <= 0x28054u) || (reg >= 0x28068u && reg <= 0x28074u))
		return "the depth surface's address";
	if (reg >= 0x28760u && reg <= 0x2877Cu && ours == 0)
		return "SX_MRTn_BLEND_OPT: the SDK's 0 (sdk/PROPOSAL-blend.md)";
	if (reg == R_DB_SHADER_CONTROL && radv == (ours | 1u << 15))
		return "the title's word: DUAL_QUAD_DISABLE clear";
	if (reg == R_SPI_PS_IN_CONTROL && ours == (radv | NL_BC_OPTIMIZE_DISABLE))
		return "the title's word: BC_OPTIMIZE_DISABLE";
	if (reg == R_SPI_BARYC_CNTL && ours == NL_BARYC_CNTL)
		return "the title's word: FRONT_FACE_ALL_BITS";
	if (reg == R_SPI_VS_OUT_CONFIG && radv == 0 && ours == VS_OUT_CONFIG_EXPORT_COUNT(1))
		return "tri_uv_vs's second parameter, which RADV drops at link time (the pixel shader does not read it)";
	if ((reg == R_GE_MAX_OUTPUT_PER_SUBGROUP && radv == 0x80u && ours == 0x40u) ||
	    (reg == R_VGT_GS_ONCHIP_CNTL && radv == 0x20040080u && ours == 0x10020040u))
		return "subgroups of 64, the PS5's, for RADV's 128 (sdk/PROPOSAL-ngg.md)";
	if (reg == R_PA_SC_BINNER_CNTL_0 && ours == 2u)
		return "the SDK's default state (sdk/PROPOSAL-binner.md)";
	if (reg == R_PA_SC_VPORT_SCISSOR_0_TL || reg == R_PA_SC_VPORT_SCISSOR_0_TL + 4)
		return "the test's scissor";
	if (reg == R_PA_SC_VPORT_ZMIN_0 || reg == R_PA_CL_VPORT_XSCALE + 16 || reg == R_PA_CL_VPORT_XSCALE + 20)
		return "the test's depth range, 0.25 .. 1";
	return NULL;
}

static uint32_t g_buf[16384];
static const struct ariel_gfx_device k_g = { 2, 2, 24, 6, 16, 1024 };   /* the BC-250 (pixel_pipe_stat_check.c) */
#define AREA_VA  0x0000012345600000ull
#define DEPTH_VA 0x0000012346000000ull

static bool record(struct state *s, const struct ariel_vs *vs, const struct ariel_shader_blob *pb, const struct nl_form *f,
		   enum nl_draw d)
{
	char err[256] = "";
	struct ariel_ps ps;
	struct ariel_depth_target dt;
	struct ariel_cmdbuf cb;
	const struct ariel_depth_target_desc zd = { .va = DEPTH_VA, .width = NL_W, .height = NL_H,
						    .format = ARIEL_DEPTH_D32_FLOAT, .htile = ARIEL_HTILE_NONE };
	const struct ariel_alloc a = { .va = 0x100000000ull, .cpu = g_buf, .size = sizeof g_buf };
	memset(s, 0, sizeof *s);
	if (ariel_ps_init(&ps, &pb->gfx, 0x100310000ull, err, sizeof err) || ariel_depth_target_init(&dt, &zd, err, sizeof err)) {
		printf("       %s\n", err);
		return false;
	}
	nl_ps(&ps, f);
	const struct nl_scene sc = { .g = &k_g, .vs = vs, .ps = &ps, .dt = &dt, .area_va = AREA_VA };
	ariel_cmd_begin(&cb, &a);
	if (!nl_record(&cb, &sc, f, d))
		return false;
	replay(s, g_buf, cb.cdw);
	return !s->bad;
}

static bool form_state(const struct state *s, const struct nl_form *f, enum nl_draw d)
{
	bool ok = ctx(s, R_SPI_SHADER_COL_FORMAT) == f->col_format && ctx(s, R_SPI_SHADER_Z_FORMAT) == f->z_format &&
		  ctx(s, R_CB_SHADER_MASK) == f->shader_mask && ctx(s, R_DB_SHADER_CONTROL) == f->db_shader_control &&
		  ctx(s, R_SPI_PS_IN_CONTROL) == (1u | f->in_control) && ctx(s, R_SPI_BARYC_CNTL) == NL_BARYC_CNTL &&
		  ctx(s, R_PA_SC_SHADER_CONTROL) == 0 && ctx(s, R_CB_TARGET_MASK) == (1ull << 4 * f->mrts) - 1;
	for (unsigned t = 0; t < 8; t++) {
		const uint64_t va = AREA_VA + t * NL_STRIDE;
		if (t < f->mrts)
			ok &= ctx(s, R_CB_COLOR0_BASE + 0x3C * t) == (uint32_t)(va >> 8) && ctx(s, R_CB_COLOR0_BASE_EXT + 4 * t) == va >> 40;
		else
			ok &= ctx(s, R_CB_COLOR0_BASE + 0x3C * t + 0x10) == 0;  /* CB_COLORt_INFO: FORMAT INVALID */
	}
	const float want0 = k_nl_args[d].threshold, want1 = d == NL_MANY ? 0.0f : want0;
	return ok && s->draws == (d == NL_MANY ? NL_MANY_DRAWS + 1 : 1u) && !memcmp(&s->at_draw[0], &want0, 4) &&
	       !memcmp(&s->at_draw[1], &want1, 4);
}

static bool read_hex(const char *dir, const char *name, uint32_t *p, unsigned max, unsigned *n)
{
	char path[512];
	snprintf(path, sizeof path, "%s/%s", dir, name);
	FILE *f = fopen(path, "r");
	if (!f) {
		perror(path);
		return false;
	}
	*n = 0;
	while (*n < max && fscanf(f, "%x", &p[*n]) == 1)
		++*n;
	fclose(f);
	return *n > 0;
}

/* returns the unnamed differences; `quiet` for the controls */
static unsigned compare(const struct state *radv, const struct state *ours, bool quiet)
{
	unsigned bad = 0;
	for (unsigned i = 0; i < N_REG; i++) {
		if (radv->have[i] == ours->have[i] && radv->first[i] == ours->first[i])
			continue;
		const uint32_t reg = ARIEL_CONTEXT_REG_BASE + 4 * i;
		const char *why = radv->have[i] && ours->have[i] ? allowed(reg, radv->first[i], ours->first[i]) : NULL;
		bad += !why;
		if (!quiet)
			printf("[radv] 0x%05x: RADV 0x%08x%s, ours 0x%08x%s: %s\n", reg, radv->first[i], radv->have[i] ? "" : " (unknown)",
			       ours->first[i], ours->have[i] ? "" : " (unknown)", why ? why : "NOT NAMED");
	}
	return bad;
}

static void test_radv(const char *dir, const struct state *ours)
{
	static struct state r;
	static uint32_t p[4096];
	unsigned n = 0;
	for (int k = 0; k < 2; k++) {
		if (!read_hex(dir, k ? "radv_mrt5_main.hex" : "radv_mrt5_preamble.hex", p, 4096, &n)) {
			check(false, "RADV's command buffer");
			return;
		}
		replay(&r, p, n);
	}
	check(!r.bad && r.draws == 1 && ctx(&r, R_SPI_SHADER_COL_FORMAT) == 0x44444u && (ctx(&r, R_DB_SHADER_CONTROL) & 0x40u),
	      "RADV's reference: one draw, five FP16 targets, KILL_ENABLE");
	check(!compare(&r, ours, false), "mrt4, split: every context register is RADV's but for the named ones");
	static struct state m;
	unsigned seen = 0;
	static const uint32_t k[] = { R_CB_COLOR0_BASE + 0x3C * 4 + 0x10, R_CB_COLOR0_ATTRIB2 + 4 * 3, R_CB_SHADER_MASK,
				      R_SPI_SHADER_COL_FORMAT, R_CB_TARGET_MASK, R_DB_SHADER_CONTROL };
	for (unsigned i = 0; i < sizeof k / sizeof k[0]; i++) {
		m = *ours;
		m.first[(k[i] - ARIEL_CONTEXT_REG_BASE) / 4] ^= 0x40u;
		seen += compare(&r, &m, true) == 1;
	}
	check(seen == sizeof k / sizeof k[0], "control: one bit changed in each of %u registers is seen", seen);
}

/* ---- 4. the checker ---- */
#define DEPTH_DW        (NL_W * NL_H)
static uint32_t *g_area, *g_depth;
static void good(const struct nl_form *f, enum nl_draw d)
{
	const uint32_t z = f->z_format == 1 ? NL_Z_EXPORT_W : NL_Z_RASTER_W;
	uint64_t n = 0;
	for (unsigned t = 0; t < NL_TARGETS; t++) {
		uint32_t *p = g_area + (uint64_t)t * NL_STRIDE / 4;
		for (unsigned y = 0; y < NL_H; y++)
			for (unsigned x = 0; x < NL_W; x++) {
				const bool in = nl_drawn(d, x, y);
				p[y * NL_W + x] = nl_color(f, t, in);
				n += !t && in;
			}
		for (unsigned i = 0; i < NL_GUARD_BYTES / 4; i++)
			p[NL_COLOR_BYTES / 4 + i] = NL_GUARD;
	}
	for (unsigned i = 0; i < DEPTH_DW; i++)
		g_depth[i] = i < n ? z : NL_Z_CLEAR_W;
}

static void test_checker(void)
{
	struct nl_result r;
	const struct nl_form *m0 = &k_nl_form[1], *rgb = &k_nl_form[2], *m4 = &k_nl_form[5];
	static const uint64_t n[NL_DRAWS] = { 215040, 0, 237ull * 448, 300ull * 448, 240ull * 448 };
	unsigned pass = 0;
	for (unsigned i = 0; i < NL_FORMS; i++)
		for (int d = 0; d < NL_DRAWS; d++) {
			good(&k_nl_form[i], (enum nl_draw)d);
			pass += nl_check(g_area, g_depth, DEPTH_DW, &k_nl_form[i], (enum nl_draw)d, &r) && r.z_want == n[d] && r.t < 0;
		}
	check(pass == NL_FORMS * NL_DRAWS, "the right memory passes, with the hand-counted pixels: %u of %zu", pass, NL_FORMS * NL_DRAWS);

	good(m4, NL_LIVE);
	check(!nl_check(g_area, g_depth, DEPTH_DW, m4, NL_DEAD, &r) && r.stray == 5 * n[0] && !r.missing && r.z_drawn == n[0],
	      "control: a full draw asked for as dead: every pixel stray");
	good(m4, NL_DEAD);
	check(!nl_check(g_area, g_depth, DEPTH_DW, m4, NL_LIVE, &r) && r.missing == 5 * n[0] && !r.stray, "control: nothing drawn, asked for as live");
	good(m4, NL_DEAD);
	g_area[(4ull * NL_STRIDE) / 4 + 100 * NL_W + 200] = k_nl_color[4];
	check(!nl_check(g_area, g_depth, DEPTH_DW, m4, NL_DEAD, &r) && r.stray == 1 && r.t == 4 && r.x == 200 && r.y == 100,
	      "control: one killed pixel written in target 4");
	good(m4, NL_SPLIT);
	g_area[(1ull * NL_STRIDE) / 4 + 100 * NL_W + NL_SPLIT_X] = nl_fill(1);
	check(!nl_check(g_area, g_depth, DEPTH_DW, m4, NL_SPLIT, &r) && r.missing == 1 && r.t == 1, "control: one live pixel not written");
	good(m0, NL_DEAD);
	g_area[(1ull * NL_STRIDE) / 4] = 0;
	check(!nl_check(g_area, g_depth, DEPTH_DW, m0, NL_DEAD, &r) && r.stray == 1 && r.t == 1, "control: a target the form does not have, written");
	good(m0, NL_DEAD);
	g_depth[7] = NL_Z_RASTER_W;
	check(!nl_check(g_area, g_depth, DEPTH_DW, m0, NL_DEAD, &r) && r.z_drawn == 1, "control: a killed pixel that wrote its depth");
	good(m0, NL_DEAD);
	g_area[NL_COLOR_BYTES / 4] = 0;
	check(!nl_check(g_area, g_depth, DEPTH_DW, m0, NL_DEAD, &r) && r.guard == 1, "control: a guard dword changed");
	good(m0, NL_LIVE);
	check(!nl_check(g_area, g_depth, DEPTH_DW, rgb, NL_LIVE, &r) && r.missing == n[0], "control: alpha written where CB_SHADER_MASK has none");
}

int main(int argc, char **argv)
{
	static uint32_t vb[4096], pb[NL_FORMS][4096];
	char err[256] = "";
	struct ariel_shader_blob v, p[NL_FORMS];
	struct ariel_vs vs;
	if (argc != 3) {
		printf("usage: %s TRI_UV_VS.asb NOLANE_DIR\n", argv[0]);
		return 1;
	}
	size_t n = read_file(argv[1], vb, sizeof vb);
	if (!n || ariel_shader_blob_parse(vb, n, &v, err, sizeof err) || ariel_vs_init(&vs, &k_g, &v.gfx, 0x100300000ull, err, sizeof err)) {
		printf("[error] %s: %s\n", argv[1], err);
		return 1;
	}
	unsigned programs = 0;
	for (unsigned i = 0; i < NL_FORMS; i++) {
		n = read_file(base_name(k_nl_form[i].blob), pb[i], sizeof pb[i]);
		if (!n || ariel_shader_blob_parse(pb[i], n, &p[i], err, sizeof err)) {
			printf("[error] %s: %s\n", k_nl_form[i].blob, err);
			return 1;
		}
		test_shape(&k_nl_form[i], p[i].gfx.code, p[i].gfx.code_bytes / 4);
		programs += k_nl_form[i].programs;
	}
	for (unsigned i = 0; i < NL_FORMS; i++) {
		const struct nl_form *f = &k_nl_form[i];
		const unsigned t = f->end_exp >> 4 & 0x3Fu;
		check(t == 9 || (t == 8 ? f->z_format : f->col_format >> 4 * t & 0xFu) != 0, "%s: the export's target has a format", f->name);
	}
	check(programs == 1059, "the forms count %u programs", programs);
	unsigned crossed = 0, pairs = 0;
	for (unsigned i = 0; i < NL_FORMS; i++)
		for (unsigned k = 0; k < NL_FORMS; k++)
			if (k_nl_form[i].end_exp != k_nl_form[k].end_exp) {
				pairs++;
				crossed += nl_code_bad(p[i].gfx.code, p[i].gfx.code_bytes / 4, &k_nl_form[k]) != NULL;
			}
	check(crossed == pairs, "control: another form's program is refused, %u of %u", crossed, pairs);
	test_kill();

	static struct state s;
	for (unsigned i = 0; i < NL_FORMS; i++) {
		unsigned ok = 0;
		for (int d = 0; d < NL_DRAWS; d++)
			ok += record(&s, &vs, &p[i], &k_nl_form[i], (enum nl_draw)d) && form_state(&s, &k_nl_form[i], (enum nl_draw)d);
		check(ok == NL_DRAWS, "%s: %u of %u draws recorded with the form's registers, targets and arguments", k_nl_form[i].name, ok,
		      (unsigned)NL_DRAWS);
	}
	record(&s, &vs, &p[5], &k_nl_form[5], NL_SPLIT);
	check(!form_state(&s, &k_nl_form[3], NL_SPLIT) && !form_state(&s, &k_nl_form[5], NL_DEAD),
	      "control: another form's registers, or another draw's arguments, are seen");
	test_radv(argv[2], &s);

	g_area = malloc(NL_AREA_BYTES);
	g_depth = malloc(DEPTH_DW * 4);
	if (!g_area || !g_depth)
		return 1;
	test_checker();
	printf("[nolane_check] %u ok, %u failed\n", g_ok, g_bad);
	return g_bad ? 3 : 0;
}
