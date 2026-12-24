// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Phase 3 step 4a: varyings on the board, offscreen.
 *
 *   tri_uv_test [--size WxH] [--iters N] [--provoking first|last]
 *               [--control provoking-last|swap|no-flat|default]
 *               [--input-kind flat|smooth|passthrough|default1|default3]
 *               [--vs tri_uv_vs.asb] [--ps tri_uv_fs.asb] [--vs0 tri_vs.asb]
 *
 * Proves that the VS -> PS interface checked in draw_ib_test (SPI_VS_OUT_CONFIG, SPI_PS_IN_CONTROL,
 * SPI_PS_INPUT_ENA and the input table from ariel_ps_inputs_init(), register by register against
 * RADV) does what a game expects. Render node, no screen, no sudo (gfx-ok).
 *
 * The pair tri_uv.vert / tri_uv.frag: location 0 smooth (a, b) = one-hot of v0 and v1, location 1
 * flat (a, c) = one-hot of v0 and v2; the PS writes (bary0, bary1, prov0, prov2) to an R8G8B8A8
 * target. Per iteration k one frame: CP DMA fills the region with CLEAR_k, then default state,
 * color target, VS, PS, the input table, viewport and scissor = target, one triangle (A for even k,
 * B for odd k); fence. The CPU reads VRAM directly; a second frame copies it to the readback heap
 * (must be equal).
 *
 * Reference on the CPU (tri_ref.h classifies pixel centers; the 1/32 px edge band is not judged):
 *   outside: CLEAR_k exactly;
 *   inside, B and A (flat, provoking vertex = v0: PA_SU_SC_MODE_CNTL.PROVOKING_VTX_LAST 0 in the
 *     default state): 255 and 0 exactly; with --provoking last (the test writes PROVOKING_VTX_LAST
 *     1 after the default state) the provoking vertex is v2: 0 and 255;
 *   inside, R and G: the barycentric weights of v0 and v1 at the pixel center (w = 1, so
 *     perspective = linear), computed in double; the PS exports them through v_cvt_pkrtz_f16_f32
 *     (FP16, round toward zero; ACO's code = RADV's, make radv-cmp) and the CB converts FP16 ->
 *     UNORM8. The tolerance is derived: the GPU's FP32 interpolation and the double reference
 *     differ by a few ulps, far below 1/255, so only a value next to a rounding boundary can move,
 *     by one step: |got - ref| <= 1. The CB's FP16 -> UNORM8 rounding is OBSERVED, not assumed:
 *     the test counts the pixels equal to round-to-nearest and to truncation of the FP16 value and
 *     prints both.
 *
 * Controls (exit 0 only if the checks see the defect):
 *   provoking-last  PA_SU_SC_MODE_CNTL.PROVOKING_VTX_LAST 1: flat = v2, B = 0, A = 255
 *   swap            the table's two entries swapped: R, G read the flat pair, B, A the smooth one
 *   no-flat         FLAT_SHADE dropped on input 1. Run it with --provoking last: the PS reads a
 *                   flat input with v_interp_mov_f32 P0, and with the provoking vertex first P0
 *                   is v0's value with or without FLAT_SHADE (observed on the board, run
 *                   20261105-090452-phase3: no pixel changed), so only a last provoking vertex
 *                   can tell the two apart
 *   default         tri_vs (no outputs) bound, table built from it: every input DEFAULT_VAL 0
 *
 * --input-kind (a board fact for tri_uv_slots_fs.asb, which reads input 1 with v_interp_mov_f32 P0,
 * P10 and P20): SPI_PS_INPUT_CNTL_1 (input 1, the flat pair, VS parameter 1) is rewritten after
 * ariel_ps_inputs_init(). Fields: Mesa 26.2.6 src/amd/registers/gfx10.json SPI_PS_INPUT_CNTL_0,
 * OFFSET [5:0], DEFAULT_VAL [9:8], FLAT_SHADE [10]:
 *   flat         the table's own word, OFFSET 1 | FLAT_SHADE = 0x401 (the default)
 *   smooth       FLAT_SHADE cleared: 0x001
 *   passthrough  OFFSET 1 | 0x20 | FLAT_SHADE = 0x421, RADV's word for an explicit (per-vertex)
 *                input (radv_cmd_buffer.c offset_to_ps_input, radv_ps_in_explicit: "Force parameter
 *                cache to be read in passthrough mode"; ACO reads vertex k with v_interp_mov_f32
 *                operand (k + 2) % 3, aco_isel_helpers.cpp; llvm-mc -mcpu=gfx1013 encodes P10 0,
 *                P20 1, P0 2, so ACO expects P0 / P10 / P20 = v0 / v1 / v2)
 *   default1     OFFSET 0x20 | DEFAULT_VAL 1 = 0x120, the constant (0, 0, 0, 1)
 *   default3     OFFSET 0x20 | DEFAULT_VAL 3 = 0x320, the constant (1, 1, 1, 1)
 *                (the DEFAULT_VAL order 0000, 0001, 1110, 1111: Mesa src/amd/common/nir/ac_nir.h
 *                AC_EXP_PARAM_DEFAULT_VAL_*, mapped to the field by offset_to_ps_input)
 * Not combined with --control or a --load-*. With tri_uv_fs.asb any kind but flat fails the check.
 *
 * --load-pairs (Part III, libSceAgc sceAgcDcbSetCxRegistersIndirect, research/libSceAgc-spec/packet-writers.md):
 * the table reaches the GPU as a PS5 title's does: {offset, value} pairs in memory, offset relative
 * to the context register space (SPI_PS_INPUT_CNTL_0 = 0x191, 0x28644 in gfx10.json), loaded by
 * LOAD_CONTEXT_REG_INDEX (opcode 0x9F, mesa sid.h PKT3_LOAD_CONTEXT_REG_INDEX "GFX8+") in its
 * offset_and_data format: dword 1 index 0 (direct address) | address bits 2-31, dword 2 address
 * bits 32-47, dword 3 data_format 1 (bit 31) with reg_offset 0, dword 4 the number of pairs (AMD PAL
 * c5e8000 src/core/hw/gfxip/gfx9/chip/gfx9_plus_merged_f32_pfp_pm4_packets.h
 * PM4_PFP_LOAD_CONTEXT_REG_INDEX; gfx9CmdUtil.cpp: "offset_and_data: read count pairs of relative
 * offset and value pairs, write at each indicated offset"). Mesa never emits that format, so its
 * support by the board's CP firmware is what this measures. The packet comes after a SET_CONTEXT_REG
 * of the table with its two entries swapped (the swap control's defect): right pixels mean the
 * pairs reached the registers. With --control swap the pairs carry the swapped table and the
 * SET_CONTEXT_REG the right one: the pixels must be wrong.
 *
 * --load-sh-pairs (libSceAgc sceAgcDcbSetShRegistersIndirect): the VS's argument SGPRs (the
 * triangle's corners, the SET_SH_REG packets ariel_cmd_set_vs_args() records) reach the GPU as
 * {offset, value} pairs, offset relative to the persistent (SH) space at 0xB000, loaded by
 * LOAD_SH_REG_INDEX (opcode 0x63, mesa sid.h PKT3_LOAD_SH_REG_INDEX "GFX8+") offset_and_data: the
 * same five dwords (PAL PM4_PFP_LOAD_SH_REG_INDEX; on GFX10.1 its index field is 1 bit, on 10.3 2
 * bits, both 0 for a direct address). It comes after the arguments of the other triangle written by
 * SET_SH_REG: right pixels mean the pairs reached the SGPRs. --control sh-pairs: the pairs carry the
 * other triangle and the SET_SH_REG the right one: the pixels must be wrong.
 *
 * --load-uc-pairs (libSceAgc sceAgcDcbSetUcRegistersIndirect): VGT_PRIMITIVE_TYPE (uconfig 0x30908,
 * offset 0x242 from 0x30000) as one pair loaded by LOAD_UCONFIG_REG_INDEX (opcode 0x64, PAL
 * IT_LOAD_UCONFIG_REG_INDEX, PM4_PFP_LOAD_UCONFIG_REG_INDEX, the same five dwords) offset_and_data,
 * after the primitive state written with DI_PT_POINTLIST (1, gfx10.json VGT_DI_PRIM_TYPE) through
 * the SDK's SET_UCONFIG_REG_INDEX index 1: right pixels mean the pair set the triangle list (4).
 * RADV writes this register only with index 1 on GFX10 (draw.c, [M-DRAW]); the load has no index.
 * --control uc-pairs: the pair carries the point list and the SET the triangle list.
 *
 * Exit codes: 0 ok (or control detected), 1 setup, 2 fence timeout (hang), 3 pixels wrong (or a
 * control not detected), 5 a guard or row padding corrupted.
 */
#define _GNU_SOURCE
#include <getopt.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/cmdbuf.h"
#include "ariel/device.h"
#include "ariel/draw.h"
#include "ariel/heap.h"
#include "ariel/ring.h"
#include "tri_ref.h"

#define GUARD_BYTES     (64u << 10)
#define TIMEOUT_NS      3000000000ull
#define SLOT_BYTES      (256u << 10)
#define MAX_ITERS       100u
#define R_PA_SU_SC_MODE_CNTL            0x28814u        /* gfx10.json */
#define PA_SU_SC_MODE_CNTL_DEFAULT      0x00000240u     /* draw.c default state = RADV's */
#define PROVOKING_VTX_LAST              (1u << 19)
#define PM4_OP_LOAD_CONTEXT_REG_INDEX   0x9Fu           /* mesa sid.h; PAL IT_LOAD_CONTEXT_REG_INDEX */
#define LOAD_REG_INDEX_OFFSET_AND_DATA  (1u << 31)      /* PAL data_format 1, ordinal 4 bit 31 */
/* OFFSET bit 5 with FLAT_SHADE: a passthrough input, the same bit as PS_INPUT_CNTL_USE_DEFAULT
 * (Mesa radv_cmd_buffer.c offset_to_ps_input, radv_ps_in_explicit: "Force parameter cache to be
 * read in passthrough mode") */
#define OFFSET_PASSTHROUGH              0x20u
#define SPI_PS_INPUT_CNTL_0_CTX         0x191u          /* (0x28644 - 0x28000) / 4, gfx10.json */
#define PM4_OP_LOAD_SH_REG_INDEX        0x63u           /* mesa sid.h; PAL IT_LOAD_SH_REG_INDEX */
#define PM4_OP_LOAD_UCONFIG_REG_INDEX   0x64u           /* PAL IT_LOAD_UCONFIG_REG_INDEX */
#define VGT_PRIMITIVE_TYPE_UC           0x242u          /* (0x30908 - 0x30000) / 4, gfx10.json */
#define DI_PT_POINTLIST                 1u              /* gfx10.json VGT_DI_PRIM_TYPE */

/* the {offset, value} pairs of the SET_SH_REG packets in ib[from, to) (offset relative to 0xB000,
 * as SET_SH_REG's own); returns the number of pairs, 0 if another packet is there or they overflow */
static unsigned sh_pairs_of(const uint32_t *ib, unsigned from, unsigned to, uint32_t *pairs, unsigned max)
{
	unsigned n = 0;
	for (unsigned i = from; i < to;) {
		uint32_t h = ib[i], body = ((h >> 16) & 0x3fffu) + 1u;
		if (h >> 30 != 3 || ((h >> 8) & 0xffu) != PM4_OP_SET_SH_REG || i + 1 + body > to)
			return 0;
		for (unsigned v = 0; v + 1 < body; v++) {
			if (n == max)
				return 0;
			pairs[2 * n] = ib[i + 1] + v;
			pairs[2 * n + 1] = ib[i + 2 + v];
			n++;
		}
		i += 1 + body;
	}
	return n;
}

static const float k_tri[2][6] = {
	{ -0.5f, -0.5f, 0.5f, -0.5f, 0.0f, 0.5f },
	{ -0.15f, -0.3f, 0.85f, -0.3f, 0.35f, 0.7f },
};

enum input_kind { KIND_FLAT, KIND_SMOOTH, KIND_PASSTHROUGH, KIND_DEFAULT1, KIND_DEFAULT3 };
static const char *const k_kind[] = { "flat", "smooth", "passthrough", "default1", "default3" };

enum control { CTL_NONE, CTL_PROVOKING_LAST, CTL_SWAP, CTL_NO_FLAT, CTL_DEFAULT, CTL_SH_PAIRS, CTL_UC_PAIRS };

static size_t read_file(const char *path, void *buf, size_t max)
{
	FILE *f = fopen(path, "rb");
	if (!f) {
		perror(path);
		return 0;
	}
	size_t n = fread(buf, 1, max, f);
	fclose(f);
	return n;
}

/* x (>= 0) rounded toward zero to the FP16 grid (normal: 11 significant bits; subnormal: 2^-24). */
static double fp16_rtz(double x)
{
	if (x <= 0.0)
		return 0.0;
	int e;
	frexp(x, &e);                   /* x = m * 2^e, m in [0.5, 1) */
	int ue = e - 11;                /* ulp of an 11-bit significand */
	if (ue < -24)
		ue = -24;
	double ulp = ldexp(1.0, ue);
	return floor(x / ulp) * ulp;
}

static uint64_t count_not(const uint32_t *p, uint64_t ndw, uint32_t want)
{
	uint64_t bad = 0;
	for (uint64_t i = 0; i < ndw; i++)
		bad += p[i] != want;
	return bad;
}

int main(int argc, char **argv)
{
	unsigned w = 2560, h = 1080, iters = 2;
	enum control ctl = CTL_NONE;
	int kind = KIND_FLAT;
	bool prov_last = false, load_pairs = false, load_sh_pairs = false, load_uc_pairs = false;
	const char *vs_path = "tests/graphics/tri_uv_vs.asb", *ps_path = "tests/graphics/tri_uv_fs.asb", *vs0_path = "tests/graphics/tri_vs.asb";
	bool bad = false;
	static const struct option lo[] = {
		{ "size", required_argument, 0, 's' },
		{ "iters", required_argument, 0, 'i' },
		{ "control", required_argument, 0, 'c' },
		{ "vs", required_argument, 0, 'v' },
		{ "ps", required_argument, 0, 'f' },
		{ "vs0", required_argument, 0, '0' },
		{ "provoking", required_argument, 0, 'P' },
		{ "load-pairs", no_argument, 0, 'L' },
		{ "load-sh-pairs", no_argument, 0, 'S' },
		{ "load-uc-pairs", no_argument, 0, 'U' },
		{ "input-kind", required_argument, 0, 'K' },
		{ 0, 0, 0, 0 },
	};
	int c;
	while ((c = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		switch (c) {
		case 's': bad |= sscanf(optarg, "%ux%u", &w, &h) != 2; break;
		case 'i': iters = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'c':
			ctl = !strcmp(optarg, "provoking-last") ? CTL_PROVOKING_LAST : !strcmp(optarg, "swap") ? CTL_SWAP :
			      !strcmp(optarg, "no-flat") ? CTL_NO_FLAT : !strcmp(optarg, "default") ? CTL_DEFAULT :
			      !strcmp(optarg, "sh-pairs") ? CTL_SH_PAIRS : !strcmp(optarg, "uc-pairs") ? CTL_UC_PAIRS :
			      (enum control)-1;
			break;
		case 'v': vs_path = optarg; break;
		case 'f': ps_path = optarg; break;
		case '0': vs0_path = optarg; break;
		case 'P':
			prov_last = !strcmp(optarg, "last");
			bad |= !prov_last && strcmp(optarg, "first");
			break;
		case 'L': load_pairs = true; break;
		case 'S': load_sh_pairs = true; break;
		case 'U': load_uc_pairs = true; break;
		case 'K':
			kind = -1;
			for (unsigned i = 0; i < sizeof k_kind / sizeof k_kind[0]; i++)
				if (!strcmp(optarg, k_kind[i]))
					kind = (int)i;
			bad |= kind < 0;
			break;
		default: bad = true; break;
		}
	}
	if ((load_pairs && ctl != CTL_NONE && ctl != CTL_SWAP) || (load_sh_pairs && ctl != CTL_NONE && ctl != CTL_SH_PAIRS) ||
	    (load_uc_pairs && ctl != CTL_NONE && ctl != CTL_UC_PAIRS) || (ctl == CTL_SH_PAIRS && !load_sh_pairs) ||
	    (ctl == CTL_UC_PAIRS && !load_uc_pairs) || load_pairs + load_sh_pairs + load_uc_pairs > 1 ||
	    (kind != KIND_FLAT && (ctl != CTL_NONE || load_pairs || load_sh_pairs || load_uc_pairs)))
		bad = true;
	if (bad || (int)ctl < 0 || !w || !h || w > 8192 || h > 8192 || !iters || iters > MAX_ITERS) {
		printf("usage: %s [--size WxH (<= 8192)] [--iters 1..%u] [--provoking first|last]"
		       " [--load-pairs | --load-sh-pairs | --load-uc-pairs]"
		       " [--control provoking-last|swap|no-flat|default|sh-pairs|uc-pairs (with a --load-*: only"
		       " swap, sh-pairs, uc-pairs respectively)]"
		       " [--input-kind flat|smooth|passthrough|default1|default3 (alone)]"
		       " [--vs FILE] [--ps FILE] [--vs0 FILE]\n", argv[0], MAX_ITERS);
		return 1;
	}

	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	uint32_t *img = NULL;
	if (ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	struct ariel_gfx_device g;
	if (ariel_gfx_device_init(&g, &d)) {
		fprintf(stderr, "[error] not a GFX10 device\n");
		goto out;
	}
	char err[256] = "";
	struct ariel_color_target rt;
	struct ariel_color_target_desc rd = { .va = ARIEL_CB_BASE_ALIGN, .width = w, .height = h,
					      .format = ARIEL_COLOR_R8G8B8A8_UNORM };
	if (ariel_color_target_init(&rt, &rd, err, sizeof err)) {
		fprintf(stderr, "[error] color target: %s\n", err);
		goto out;
	}
	const uint64_t region = GUARD_BYTES + rt.size_bytes + GUARD_BYTES;
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, region + (2 << 20), true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, region + (2 << 20), true))
		goto out;
	static uint32_t blob[3][4096];
	size_t sz[3] = { read_file(vs_path, blob[0], sizeof blob[0]), read_file(ps_path, blob[1], sizeof blob[1]),
			 read_file(vs0_path, blob[2], sizeof blob[2]) };
	if (!sz[0] || !sz[1] || !sz[2])
		goto out;
	struct ariel_vs vs, vs0;
	struct ariel_ps ps;
	if (ariel_vs_load_blob(&vs, &d, &vram, blob[0], sz[0], err, sizeof err) ||
	    ariel_ps_load_blob(&ps, &d, &vram, blob[1], sz[1], err, sizeof err) ||
	    ariel_vs_load_blob(&vs0, &d, &vram, blob[2], sz[2], err, sizeof err)) {
		fprintf(stderr, "[error] shader blob refused: %s\n", err);
		goto out;
	}
	if (vs.abi.arg_bytes != 24 || vs0.abi.arg_bytes != 24 || ps.abi.arg_bytes || vs.param_mask != 0x3 ||
	    ps.input_mask != 0x3 || ps.flat_mask != 0x2 || vs0.param_mask) {
		fprintf(stderr, "[error] blobs: VS args %u params 0x%x, PS args %u inputs 0x%x flat 0x%x, VS0 params 0x%x; "
			"expected tri_uv_vs (24, 0x3), tri_uv_fs (0, 0x3, 0x2), tri_vs (0)\n", vs.abi.arg_bytes,
			vs.param_mask, ps.abi.arg_bytes, ps.input_mask, ps.flat_mask, vs0.param_mask);
		goto out;
	}
	const struct ariel_vs *bound = ctl == CTL_DEFAULT ? &vs0 : &vs;
	struct ariel_ps_inputs in;
	ariel_ps_inputs_init(&in, bound, &ps);
	if (ctl == CTL_SWAP) {
		uint32_t t = in.cntl[0];
		in.cntl[0] = in.cntl[1];
		in.cntl[1] = t;
	} else if (ctl == CTL_NO_FLAT) {
		in.cntl[1] &= ~PS_INPUT_CNTL_FLAT_SHADE;
	}
	if (kind != KIND_FLAT) {
		if (in.n != 2 || in.cntl[1] != (PS_INPUT_CNTL_OFFSET(1) | PS_INPUT_CNTL_FLAT_SHADE)) {
			fprintf(stderr, "[error] --input-kind: input 1 is 0x%08x of %u entries (want 0x%08x of 2)\n",
				in.cntl[1], in.n, PS_INPUT_CNTL_OFFSET(1) | PS_INPUT_CNTL_FLAT_SHADE);
			goto out;
		}
		in.cntl[1] = kind == KIND_SMOOTH ? PS_INPUT_CNTL_OFFSET(1) :
			     kind == KIND_PASSTHROUGH ? PS_INPUT_CNTL_OFFSET(1 | OFFSET_PASSTHROUGH) | PS_INPUT_CNTL_FLAT_SHADE :
			     PS_INPUT_CNTL_USE_DEFAULT | PS_INPUT_CNTL_DEFAULT_VAL(kind == KIND_DEFAULT1 ? 1 : 3);
		printf("[cfg] --input-kind %s: SPI_PS_INPUT_CNTL_1 = 0x%08x\n", k_kind[kind], in.cntl[1]);
	}
	struct ariel_alloc area, copy;
	if (!ariel_heap_alloc(&vram, region, 1 << 16, &area) || !ariel_heap_alloc(&readback, region, 1 << 16, &copy))
		goto out;
	rd.va = area.va + GUARD_BYTES;
	if (ariel_color_target_init(&rt, &rd, err, sizeof err)) {
		fprintf(stderr, "[error] color target: %s\n", err);
		goto out;
	}
	/* --load-pairs: the table as {offset, value} pairs in memory; the SET_CONTEXT_REG carries the
	 * other order (the poison, or with the control the right table) */
	struct ariel_ps_inputs set_in = in;
	struct ariel_alloc pairs = { 0 };
	if ((load_sh_pairs || load_uc_pairs) && !ariel_heap_alloc(&upload, 4096, 256, &pairs)) {
		fprintf(stderr, "[error] --load-sh-pairs / --load-uc-pairs: no pair memory\n");
		goto out;
	}
	if (load_uc_pairs) {
		uint32_t *p = pairs.cpu;
		p[0] = VGT_PRIMITIVE_TYPE_UC;
		p[1] = ctl == CTL_UC_PAIRS ? DI_PT_POINTLIST : ARIEL_PRIM_TRILIST;
		printf("[cfg] --load-uc-pairs: pair at 0x%" PRIx64 " {0x%x, %u}; primitive state before it with %u\n",
		       pairs.va, p[0], p[1], ctl == CTL_UC_PAIRS ? ARIEL_PRIM_TRILIST : DI_PT_POINTLIST);
	}
	if (load_pairs) {
		if (in.n != 2 || !ariel_heap_alloc(&upload, 4096, 256, &pairs)) {
			fprintf(stderr, "[error] --load-pairs: %u table entries (want 2) or no pair memory\n", in.n);
			goto out;
		}
		uint32_t *p = pairs.cpu;
		for (unsigned i = 0; i < in.n; i++) {
			p[2 * i] = SPI_PS_INPUT_CNTL_0_CTX + i;
			p[2 * i + 1] = in.cntl[i];
		}
		set_in.cntl[0] = in.cntl[1];
		set_in.cntl[1] = in.cntl[0];
		printf("[cfg] --load-pairs: pairs at 0x%" PRIx64 " {0x%x, 0x%08x} {0x%x, 0x%08x}; SET_CONTEXT_REG before "
		       "them 0x%08x 0x%08x\n", pairs.va, p[0], p[1], p[2], p[3], set_in.cntl[0], set_in.cntl[1]);
	}
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, SLOT_BYTES, NULL))
		goto out;
	img = malloc(region);
	if (!img)
		goto out;
	static const char *k_ctl[] = { "", "  CONTROL: provoking vertex last", "  CONTROL: input table swapped",
				       "  CONTROL: FLAT_SHADE dropped on input 1", "  CONTROL: tri_vs bound (inputs default)" };
	printf("[cfg] color %ux%u R8G8B8A8 linear at 0x%" PRIx64 " (pitch %u); VS params 0x%x, PS inputs 0x%x flat 0x%x; "
	       "SPI_PS_INPUT_CNTL %u entries 0x%08x 0x%08x (defaulted 0x%x); SPI_VS_OUT_CONFIG 0x%08x, SPI_PS_IN_CONTROL "
	       "0x%08x, SPI_PS_INPUT_ENA 0x%08x; provoking vertex %s (reference); %u iteration(s)%s\n", w, h, rd.va,
	       rt.pitch_bytes, bound->param_mask, ps.input_mask, ps.flat_mask, in.n, in.cntl[0], in.cntl[1], in.defaulted,
	       bound->spi_vs_out_config, ps.spi_ps_in_control, ps.spi_ps_input_ena, prov_last ? "last (v2)" : "first (v0)",
	       iters, load_pairs && ctl == CTL_SWAP ? "  CONTROL: the pairs carry the swapped table" :
	       ctl == CTL_SH_PAIRS ? "  CONTROL: the SH pairs carry the other triangle" :
	       ctl == CTL_UC_PAIRS ? "  CONTROL: the uconfig pair carries a point list" : k_ctl[ctl]);

	const uint64_t g_dw = GUARD_BYTES / 4;
	unsigned bad_iters = 0, guard_iters = 0, copy_iters = 0, ctl_seen = 0;
	uint64_t tot_judged = 0, tot_rn = 0, tot_tr = 0, tot_off1 = 0;
	for (unsigned k = 0; k < iters; k++) {
		const float *tv = k_tri[k & 1];
		struct tri_ref t;
		if (tri_ref_init(&t, tv, w, h)) {
			fprintf(stderr, "[error] degenerate triangle\n");
			goto out;
		}
		const double area2 = (t.x[1] - t.x[0]) * (t.y[2] - t.y[0]) - (t.x[2] - t.x[0]) * (t.y[1] - t.y[0]);
		uint32_t clear = 0x3C5A0000u ^ (k * 0x9E37u);

		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		bool ok = ariel_cmd_fill(&fr.cb, area.va, region, clear, true);
		ok &= ariel_cmd_gfx_default_state(&fr.cb, &g);
		if (prov_last != (ctl == CTL_PROVOKING_LAST)) {        /* the control flips the GPU's only */
			uint32_t v = PA_SU_SC_MODE_CNTL_DEFAULT | PROVOKING_VTX_LAST;
			ok &= ariel_cmd_set_context_regs(&fr.cb, R_PA_SU_SC_MODE_CNTL, &v, 1);
		}
		ok &= ariel_cmd_set_color_target(&fr.cb, 0, &rt);
		ok &= ariel_cmd_set_vs(&fr.cb, bound);
		{       /* the primitive state after the VS (sdk/PROPOSAL-prim-state.md) */
			struct ariel_prim_state pst;
			ok &= ariel_prim_state_init(&pst, bound, ARIEL_PRIM_TRILIST);
			if (load_uc_pairs && ctl != CTL_UC_PAIRS)
				pst.vgt_primitive_type = DI_PT_POINTLIST;       /* the poison the pair replaces */
			ok &= ariel_cmd_set_prim_state(&fr.cb, &pst);
			if (load_uc_pairs) {
				uint32_t *pk = ariel_cmd_reserve(&fr.cb, 5);
				if (!pk) {
					ok = false;
				} else {
					pk[0] = PM4_PKT3(PM4_OP_LOAD_UCONFIG_REG_INDEX, 3);
					pk[1] = (uint32_t)pairs.va & ~3u;       /* index 0: direct address */
					pk[2] = (uint32_t)(pairs.va >> 32);
					pk[3] = LOAD_REG_INDEX_OFFSET_AND_DATA; /* reg_offset 0 */
					pk[4] = 1;                              /* one pair */
				}
			}
		}
		ok &= ariel_cmd_set_ps(&fr.cb, &ps);
		ok &= ariel_cmd_set_ps_inputs(&fr.cb, &set_in);
		if (load_pairs) {
			uint32_t *pk = ariel_cmd_reserve(&fr.cb, 5);
			if (!pk) {
				ok = false;
			} else {
				pk[0] = PM4_PKT3(PM4_OP_LOAD_CONTEXT_REG_INDEX, 3);
				pk[1] = (uint32_t)pairs.va & ~3u;       /* index 0: direct address */
				pk[2] = (uint32_t)(pairs.va >> 32);
				pk[3] = LOAD_REG_INDEX_OFFSET_AND_DATA; /* reg_offset 0 */
				pk[4] = in.n;                           /* pairs */
			}
		}
		ok &= ariel_cmd_set_viewport(&fr.cb, 0.0f, 0.0f, (float)w, (float)h, 0.0f, 1.0f);
		ok &= ariel_cmd_set_scissor(&fr.cb, 0, 0, w, h);
		if (load_sh_pairs) {
			/* the right corners and the other triangle's: the pairs from one, SET_SH_REG of the other */
			const float *other = k_tri[(k + 1) & 1];
			const float *by_pairs = ctl == CTL_SH_PAIRS ? other : tv, *by_set = ctl == CTL_SH_PAIRS ? tv : other;
			unsigned at = fr.cb.cdw;
			ok &= ariel_cmd_set_vs_args(&fr.cb, bound, by_pairs, 24);
			uint32_t *pp = pairs.cpu;
			unsigned np = ok ? sh_pairs_of(fr.cb.buf, at, fr.cb.cdw, pp, 64) : 0;
			fr.cb.cdw = at;                                 /* drop it: the pairs carry it */
			if (!np) {
				fprintf(stderr, "[error] --load-sh-pairs: the argument packets are not plain SET_SH_REG\n");
				goto out;
			}
			if (k == 0) {
				printf("[cfg] --load-sh-pairs: %u pairs at 0x%" PRIx64 ":", np, pairs.va);
				for (unsigned i = 0; i < np; i++)
					printf(" {0x%x, 0x%08x}", pp[2 * i], pp[2 * i + 1]);
				printf("\n");
			}
			ok &= ariel_cmd_set_vs_args(&fr.cb, bound, by_set, 24);
			uint32_t *pk = ariel_cmd_reserve(&fr.cb, 5);
			if (!pk) {
				ok = false;
			} else {
				pk[0] = PM4_PKT3(PM4_OP_LOAD_SH_REG_INDEX, 3);
				pk[1] = (uint32_t)pairs.va & ~3u;       /* index 0: direct address */
				pk[2] = (uint32_t)(pairs.va >> 32);
				pk[3] = LOAD_REG_INDEX_OFFSET_AND_DATA; /* reg_offset 0 */
				pk[4] = np;                             /* pairs */
			}
		} else {
			ok &= ariel_cmd_set_vs_args(&fr.cb, bound, tv, 24);
		}
		ok &= ariel_cmd_set_vertex_offset(&fr.cb, bound, 0);  /* the base vertex (step 5) */
		ok &= ariel_cmd_set_ps_args(&fr.cb, &ps, NULL, 0);
		ok &= ariel_cmd_draw_auto(&fr.cb, 3);
		if (!ok) {
			fprintf(stderr, "[error] recording failed\n");
			goto out;
		}
		unsigned ib_dw = fr.cb.cdw;
		if (ariel_ring_submit(&ring, &fr))
			goto out;
		if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
			fprintf(stderr, "[ERROR] iteration %u: draw frame fence did not signal (GPU hang?)\n", k);
			rc = 2;
			goto out;
		}
		memcpy(img, area.cpu, region);
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		if (!ariel_cmd_copy(&fr.cb, copy.va, area.va, region, true) || ariel_ring_submit(&ring, &fr))
			goto out;
		if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
			fprintf(stderr, "[ERROR] iteration %u: copy frame fence did not signal\n", k);
			rc = 2;
			goto out;
		}
		uint64_t cdiff = 0;
		const uint32_t *cp = copy.cpu;
		for (uint64_t i = 0; i < region / 4; i++)
			cdiff += cp[i] != img[i];
		if (cdiff && !copy_iters++)
			printf("[ERROR] iteration %u: direct VRAM read and GPU copy differ in %" PRIu64 " dwords\n", k, cdiff);

		/* ---- pixels ---- */
		uint64_t judged = 0, wrong = 0, inside = 0, outside = 0, unjudged = 0, pad_bad = 0;
		uint64_t rn_eq = 0, tr_eq = 0, off1 = 0, flat_bad = 0;
		unsigned shown = 0;
		const uint32_t *ci = img + GUARD_BYTES / 4;
		const unsigned row_dw = rt.pitch_bytes / 4;
		for (unsigned y = 0; y < h; y++) {
			const uint32_t *row = ci + (uint64_t)y * row_dw;
			for (unsigned x = 0; x < w; x++) {
				double px = x + 0.5, py = y + 0.5;
				int cl = tri_ref_classify(&t, px, py);
				if (cl == TRI_EDGE) {
					unjudged++;
					continue;
				}
				judged++;
				uint32_t v = row[x];
				bool good;
				if (cl == TRI_OUT) {
					outside++;
					good = v == clear;
				} else {
					inside++;
					/* barycentric weights of v0, v1 at the center (w = 1) */
					double l1 = ((px - t.x[0]) * (t.y[2] - t.y[0]) - (t.x[2] - t.x[0]) * (py - t.y[0])) / area2;
					double l2 = ((t.x[1] - t.x[0]) * (py - t.y[0]) - (px - t.x[0]) * (t.y[1] - t.y[0])) / area2;
					double l0 = 1.0 - l1 - l2;
					const double lam[2] = { l0, l1 };
					good = true;
					for (unsigned ch = 0; ch < 2; ch++) {
						double f = fp16_rtz(lam[ch] > 1.0 ? 1.0 : lam[ch]);
						int rn = (int)floor(f * 255.0 + 0.5), tr = (int)floor(f * 255.0);
						int got = (int)((v >> (8 * ch)) & 0xFF);
						rn_eq += got == rn;
						tr_eq += got == tr;
						off1 += got != rn && abs(got - rn) == 1;
						good &= abs(got - rn) <= 1;
					}
					/* (B, A) = (prov0, prov2): (1, 0) with v0 provoking, (0, 1) with v2 */
					uint32_t want_ba = prov_last ? 0xFF00u : 0x00FFu;
					if (((v >> 16) & 0xFFFF) != want_ba) {
						flat_bad++;
						good = false;
					}
				}
				if (!good) {
					wrong++;
					if (shown++ < 8)
						printf("[px]  (%u, %u) %s: 0x%08x\n", x, y, cl == TRI_OUT ? "outside, expected clear" :
						       "inside", v);
				}
			}
			for (unsigned x = w; x < row_dw; x++)
				pad_bad += row[x] != clear;
		}
		uint64_t g1 = count_not(img, g_dw, clear), g2 = count_not(img + (GUARD_BYTES + rt.size_bytes) / 4, g_dw, clear);
		printf("[uv]  iteration %u (triangle %c): IB %u dwords; %" PRIu64 " judged px (%" PRIu64 " inside, %" PRIu64
		       " outside), %" PRIu64 " in an edge band; %" PRIu64 " wrong (flat B/A wrong in %" PRIu64 "); smooth R/G "
		       "channels: %" PRIu64 " = round-to-nearest, %" PRIu64 " = truncation, %" PRIu64 " off by one from "
		       "round-to-nearest (of %" PRIu64 "); row padding %" PRIu64 " changed; guards %" PRIu64 " + %" PRIu64
		       " changed\n", k, (k & 1) ? 'B' : 'A', ib_dw, judged, inside, outside, unjudged, wrong, flat_bad, rn_eq,
		       tr_eq, off1, 2 * inside, pad_bad, g1, g2);
		bool pixels_ok = judged && inside && !wrong;
		bool bounds_ok = !pad_bad && !g1 && !g2;
		tot_judged += 2 * inside;
		tot_rn += rn_eq;
		tot_tr += tr_eq;
		tot_off1 += off1;
		if (ctl == CTL_NONE) {
			bad_iters += !pixels_ok;
			guard_iters += !bounds_ok;
		} else {
			ctl_seen += bounds_ok && !pixels_ok;
		}
	}
	if (ctl != CTL_NONE) {
		bool seen = ctl_seen == iters && !copy_iters;
		printf("%s control: the checks saw the planted defect in %u of %u iterations\n", seen ? "[ok]" : "[ERROR]",
		       ctl_seen, iters);
		rc = seen ? 0 : 3;
		goto out;
	}
	printf("[obs] CB FP16 -> UNORM8 over %" PRIu64 " smooth channels: %" PRIu64 " (%.4f%%) equal round-to-nearest, "
	       "%" PRIu64 " (%.4f%%) equal truncation, %" PRIu64 " off by one from round-to-nearest\n", tot_judged, tot_rn,
	       tot_judged ? 100.0 * tot_rn / tot_judged : 0.0, tot_tr, tot_judged ? 100.0 * tot_tr / tot_judged : 0.0,
	       tot_off1);
	if (!bad_iters && !guard_iters && !copy_iters)
		printf("[ok] varyings correct in all %u iterations: flat exact, smooth within the derived "
		       "one step, outside = clear, padding and guards intact, direct read = GPU copy\n", iters);
	rc = guard_iters ? 5 : (bad_iters || copy_iters) ? 3 : 0;

out:
	free(img);
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	printf("[end] exit code %d\n", rc);
	return rc;
}
