// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceAgc shader objects (sdk/PROPOSAL-agc-runtime.md, option 1A;
 * research/libSceAgc-spec/command-buffer-and-shaders.md, "sceAgcCreateShader").
 *
 * A PS5 shader reaches the title as a header (the SDK's Shader object, in the title's own
 * memory) and the GPU code. The header's pointers are stored relative to their own address;
 * sceAgcCreateShader turns them into addresses in place, binds the code and writes the code's
 * address into the shader's program register pair, then hands the same header back as the shader
 * object. Nothing is translated: the code is GFX10 machine code the board runs as it is.
 *
 * Layout (the same in Kyty 4733b7e Graphics.cpp:1432 / Shader.h:974, AnyPS5 6c1efc7
 * SceShaders.hpp:68 and prosper 3ea5cb9 hle_agc.cpp:1283, which checks it against its titles'
 * blobs; level 3):
 *   0x00 u32 file_header '1234'   0x04 u32 version 0x18   0x08 user_data   0x10 code
 *   0x18 cx_registers   0x20 sh_registers   0x28 specials   0x30 input_semantics
 *   0x38 output_semantics   0x40 u32 header_size   0x44 u32 shader_size
 *   0x48 u32 embedded_constant_buffer_size_dqw   0x4c u32 target   0x50 u32 num_input_semantics
 *   0x54 u16 scratch_size_dw_per_thread   0x56 u16 num_output_semantics
 *   0x58 u16 special_sizes_bytes   0x5a u8 type   0x5b u8 num_cx_registers
 *   0x5c u8 num_sh_registers
 * user_data: 0x00 direct_resource_offset, 0x08 sharp_resource_offset[4], then counts.
 */
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "process.h"

struct agc_reg_pair {
	uint32_t offset;
	uint32_t value;
};

struct agc_user_data {
	uint16_t *direct_resource_offset;
	uint16_t *sharp_resource_offset[4];
	uint16_t eud_size_dw, srt_size_dw, direct_resource_count, sharp_resource_count[4];
};

struct agc_shader {
	uint32_t file_header;
	uint32_t version;
	struct agc_user_data *user_data;
	const volatile void *code;
	struct agc_reg_pair *cx_registers;
	struct agc_reg_pair *sh_registers;
	void *specials;
	uint32_t *input_semantics;
	uint32_t *output_semantics;
	uint32_t header_size;
	uint32_t shader_size;
	uint32_t embedded_constant_buffer_size_dqw;
	uint32_t target;
	uint32_t num_input_semantics;
	uint16_t scratch_size_dw_per_thread;
	uint16_t num_output_semantics;
	uint16_t special_sizes_bytes;
	uint8_t type;
	uint8_t num_cx_registers;
	uint8_t num_sh_registers;
};
_Static_assert(__builtin_offsetof(struct agc_shader, header_size) == 0x40, "header_size");
_Static_assert(__builtin_offsetof(struct agc_shader, type) == 0x5a, "type");
_Static_assert(__builtin_offsetof(struct agc_shader, num_sh_registers) == 0x5c, "num_sh_registers");
_Static_assert(__builtin_offsetof(struct agc_user_data, eud_size_dw) == 0x28, "eud_size_dw");

#define AGC_SHADER_MAGIC   0x34333231u  /* '1234' */
#define AGC_SHADER_VERSION 0x18u

/*
 * AGC_SHADER_MUTATION n breaks one rule of the parts written from research/clean-room/av-agc.md and
 * agc-shader-facts.md for the tests (test_agc_shader_r<n>, `make -C system check-agc-shader` names the check each one must
 * fail); 0 in every other build.
 */
#ifndef AGC_SHADER_MUTATION
#define AGC_SHADER_MUTATION 0
#endif
#define SHADER_MUT(n) (AGC_SHADER_MUTATION == (n))

/* a register's dword offset in its space, from its byte address (mesa gfx10.json) */
#define SH_REG(address)      (((address) - 0xb000u) / 4u)
#define CONTEXT_REG(address) (((address) - 0x28000u) / 4u)

/*
 * The shader types (the header's byte 0x5a) and, for each, the SH register that takes the code's
 * address: the low half, the high half right after it. 0: the type has none.
 *   - 0, 1: the compute and pixel stages; 2, 3: a merged geometry or hull stage, which GFX10 starts
 *     from the ES or LS address (RADV programs it there);
 *   - 4, 5: the front halves of those two stages, which hold no program register;
 *   - 6, 7: the back halves, SPI_SHADER_PGM_LO_GS / _HS. Ariel's choice: title A's type 6 header
 *     carries a PGM_LO_GS pair at 0, but no source says what the console's front half finds in the
 *     s[6:7] it jumps to; a board test decides it;
 *   - 8: a fetch shader, no register.
 */
enum { KIND_COMPUTE, KIND_PIXEL, KIND_GEOMETRY, KIND_HULL, KIND_GEOMETRY_FRONT, KIND_HULL_FRONT, KIND_GEOMETRY_BACK,
       KIND_HULL_BACK, KIND_FETCH, KIND_COUNT };

static const uint16_t g_program_reg[KIND_COUNT] = {
	[KIND_COMPUTE] = SH_REG(0xb830u),               /* COMPUTE_PGM_LO */
	[KIND_PIXEL] = SH_REG(0xb020u),                 /* SPI_SHADER_PGM_LO_PS */
	[KIND_GEOMETRY] = SH_REG(0xb320u),              /* SPI_SHADER_PGM_LO_ES */
	[KIND_HULL] = SH_REG(0xb520u),                  /* SPI_SHADER_PGM_LO_LS */
	[KIND_HULL_FRONT] = SHADER_MUT(22) ? SH_REG(0xb520u) : 0u,
	[KIND_GEOMETRY_BACK] = SH_REG(0xb220u),         /* SPI_SHADER_PGM_LO_GS */
	[KIND_HULL_BACK] = SH_REG(0xb420u),             /* SPI_SHADER_PGM_LO_HS */
};

static void shader_stop(const char *why, const struct agc_shader *h)
{
	char msg[256];
	if (h)
		snprintf(msg, sizeof msg, "sceAgcCreateShader: %s (header %p, type %u, size %u, %u SH registers)\n",
			 why, (const void *)h, h->type, h->shader_size, h->num_sh_registers);
	else
		snprintf(msg, sizeof msg, "sceAgcCreateShader: %s\n", why);
	ariel_stop(msg);
}

/* a pointer stored relative to its own address becomes an address; null stays null */
#define RELOCATE(field) \
	do { \
		if (field) \
			field = (__typeof__(field))((uintptr_t)(field) + (uintptr_t)&(field)); \
	} while (0)

static unsigned g_shaders;

/*
 * ariel-run --dump-shaders DIR (a diagnostic, g_ariel.dump_shaders): every geometry or hull shader
 * (types 2-7) a title creates is written to DIR as shader-<seq>-t<type>.hdr (header_size bytes of
 * the header as the title passed it, before relocation), .code (shader_size bytes) and .txt (the
 * fields after creation: registers with the program address patched, specials, user data,
 * semantics), for disassembly off the board (llvm-objdump --mcpu=gfx1013). <seq> counts the dumped
 * shaders only; a header address already dumped is skipped. A failed write prints a line and the
 * run goes on. Control: AGC_DUMP_MUTATION 1 copies the header after relocation (test_agc_shader).
 */
#ifndef AGC_DUMP_MUTATION
#define AGC_DUMP_MUTATION 0
#endif
#define DUMP_MAX_HEADER (64u << 10)
#define DUMP_MAX_SHADERS 256u

static pthread_mutex_t g_dump_lock = PTHREAD_MUTEX_INITIALIZER;
static const void *g_dumped[DUMP_MAX_SHADERS];
static unsigned g_ndumped;
static int g_dump_full;

/* header_size raw bytes of a type 2-7 header when dumping is on; NULL otherwise or when refused */
static void *dump_copy(const struct agc_shader *h)
{
	if (!g_ariel.dump_shaders || h->type < 2 || h->type > 7)
		return NULL;
	if (h->header_size == 0 || h->header_size > DUMP_MAX_HEADER) {
		printf("[agc] dump: header %p (type %u) has header_size %u (0 or above 64 KiB): not dumped\n",
		       (const void *)h, h->type, h->header_size);
		return NULL;
	}
	void *raw = malloc(h->header_size);
	if (!raw) {
		printf("[agc] dump: no memory for header %p's %u bytes: not dumped\n", (const void *)h, h->header_size);
		return NULL;
	}
	memcpy(raw, h, h->header_size);
	return raw;
}

static int dump_bytes(const char *path, const volatile void *p, size_t n)
{
	FILE *f = fopen(path, "wb");
	if (!f) {
		printf("[agc] dump: cannot open %s: %s\n", path, strerror(errno));
		return -1;
	}
	size_t w = fwrite((const void *)p, 1, n, f);
	if (fclose(f) != 0 || w != n) {
		printf("[agc] dump: %s: %zu of %zu bytes written\n", path, w, n);
		return -1;
	}
	return 0;
}

static void dump_pairs(FILE *f, const char *name, const struct agc_reg_pair *r, unsigned n)
{
	fprintf(f, "%s_registers %u%s\n", name, n, n && !r ? " (no table)" : "");
	for (unsigned i = 0; r && i < n; i++)
		fprintf(f, "%s %#x=%#x\n", name, r[i].offset, r[i].value);
}

static void dump_dwords(FILE *f, const char *name, const uint32_t *w, unsigned n)
{
	fprintf(f, "%s %u%s", name, n, n && !w ? " (no table)" : "");
	for (unsigned i = 0; w && i < n; i++)
		fprintf(f, "%s%#x", i % 8 ? " " : "\n  ", w[i]);
	fprintf(f, "\n");
}

static void dump_u16(FILE *f, const char *name, const uint16_t *t, unsigned n)
{
	fprintf(f, "%s %u%s", name, n, n && !t ? " (no table)" : "");
	for (unsigned i = 0; t && i < n; i++)
		fprintf(f, "%s%#x", i % 8 ? " " : "\n  ", t[i]);
	fprintf(f, "\n");
}

/* called after the checks passed and the program address was written; frees raw */
static void dump_shader(const struct agc_shader *h, void *raw)
{
	ariel_defer_begin();
	pthread_mutex_lock(&g_dump_lock);
	int seen = 0;
	for (unsigned i = 0; i < g_ndumped; i++)
		seen |= g_dumped[i] == (const void *)h;
	if (seen || g_dump_full)
		goto out;
	if (g_ndumped == DUMP_MAX_SHADERS) {
		g_dump_full = 1;
		printf("[agc] dump: %u shaders dumped, no more\n", DUMP_MAX_SHADERS);
		goto out;
	}
	unsigned seq = g_ndumped;
	g_dumped[g_ndumped++] = h;
	char path[4096];
	const char *dir = g_ariel.dump_shaders;
	printf("[agc] dump: shader-%u-t%u (header %p, code %p, %u bytes)\n", seq, h->type, (const void *)h,
	       (const void *)h->code, h->shader_size);
	snprintf(path, sizeof path, "%s/shader-%u-t%u.hdr", dir, seq, h->type);
	dump_bytes(path, raw, h->header_size);
	snprintf(path, sizeof path, "%s/shader-%u-t%u.code", dir, seq, h->type);
	dump_bytes(path, h->code, h->shader_size);
	snprintf(path, sizeof path, "%s/shader-%u-t%u.txt", dir, seq, h->type);
	FILE *f = fopen(path, "w");
	if (!f) {
		printf("[agc] dump: cannot open %s: %s\n", path, strerror(errno));
		goto out;
	}
	fprintf(f, "header %p\ncode %p\ntype %u\ntarget %#x\nheader_size %u\nshader_size %u\n"
		"embedded_constant_buffer_size_dqw %u\nscratch_size_dw_per_thread %u\n",
		(const void *)h, (const void *)h->code, h->type, h->target, h->header_size, h->shader_size,
		h->embedded_constant_buffer_size_dqw, h->scratch_size_dw_per_thread);
	dump_pairs(f, "cx", h->cx_registers, h->num_cx_registers);
	dump_pairs(f, "sh", h->sh_registers, h->num_sh_registers);
	dump_dwords(f, "specials_dwords", h->specials, h->special_sizes_bytes / 4u);
	const struct agc_user_data *u = h->user_data;
	if (u) {
		fprintf(f, "eud_size_dw %u\nsrt_size_dw %u\ndirect_resource_count %u\nsharp_resource_count %u %u %u %u\n",
			u->eud_size_dw, u->srt_size_dw, u->direct_resource_count, u->sharp_resource_count[0],
			u->sharp_resource_count[1], u->sharp_resource_count[2], u->sharp_resource_count[3]);
		dump_u16(f, "direct_resource_offset", u->direct_resource_offset, u->direct_resource_count);
		for (int i = 0; i < 4; i++) {
			char name[32];
			snprintf(name, sizeof name, "sharp_resource_offset[%d]", i);
			dump_u16(f, name, u->sharp_resource_offset[i], u->sharp_resource_count[i]);
		}
	} else {
		fprintf(f, "user_data none\n");
	}
	dump_dwords(f, "input_semantics", h->input_semantics, h->num_input_semantics);
	dump_dwords(f, "output_semantics", h->output_semantics, h->num_output_semantics);
	if (ferror(f) | (fclose(f) != 0))
		printf("[agc] dump: %s: a write failed\n", path);
out:
	pthread_mutex_unlock(&g_dump_lock);
	ariel_defer_end();
	free(raw);
}

/* the SH registers the header carries, as offset=value (observation for the spec) */
static void log_sh(const struct agc_shader *h)
{
	char line[512];
	int k = snprintf(line, sizeof line, "[agc]   SH");
	for (unsigned i = 0; h->sh_registers && i < h->num_sh_registers && k < (int)sizeof line - 24; i++)
		k += snprintf(line + k, sizeof line - k, " %#x=%#x", h->sh_registers[i].offset, h->sh_registers[i].value);
	printf("%s\n", line);
}

int sceAgcCreateShader(struct agc_shader **dst, void *header, const volatile void *code)
{
	ARIEL_CALL_HOT("%p, %p, %p", (void *)dst, header, (const void *)code);
	struct agc_shader *h = header;
	if (!dst || !h || !code)
		shader_stop("a null argument (title A's wrapper refuses these before the call)", NULL);
	if (h->file_header != AGC_SHADER_MAGIC || h->version != AGC_SHADER_VERSION) {
		char why[96];
		snprintf(why, sizeof why, "header %#x version %#x, not '1234' 0x18", h->file_header, h->version);
		shader_stop(why, NULL);
	}
	uint64_t base = (uint64_t)(uintptr_t)code;
	if (base & 0xff || base >> 48)
		shader_stop("code not 256-byte aligned or above 48 bits (the program register's range)", h);
	if (h->shader_size == 0 || h->shader_size & 3)
		shader_stop("a code size of 0 or not whole dwords", h);
	void *dump_raw = AGC_DUMP_MUTATION == 1 ? NULL : dump_copy(h);  /* the header as passed */
	RELOCATE(h->cx_registers);
	RELOCATE(h->sh_registers);
	RELOCATE(h->user_data);
	RELOCATE(h->specials);
	RELOCATE(h->input_semantics);
	RELOCATE(h->output_semantics);
	if (h->user_data) {
		RELOCATE(h->user_data->direct_resource_offset);
		for (int i = 0; i < 4; i++)
			RELOCATE(h->user_data->sharp_resource_offset[i]);
	}
	if (AGC_DUMP_MUTATION == 1)
		dump_raw = dump_copy(h);        /* the control: the relocated header */
	h->code = code;
	if (h->type >= KIND_COUNT) {
		log_sh(h);
		shader_stop("a shader type Ariel has not seen", h);
	}

	/* The code address goes to the type's PGM_LO and the PGM_HI after it (MEM_BASE, bits 0-7:
	 * gfx10.json SPI_SHADER_PGM_HI_PS / COMPUTE_PGM_HI). Kyty and prosper write the address over
	 * what the header holds; AnyPS5 adds the header's value to it as an offset. While the header
	 * holds 0 the two agree; any other value stops the run (not known which is right). */
	int patched = 0;
	const uint32_t lo_off = g_program_reg[h->type];
	if (lo_off) {
		struct agc_reg_pair *r = h->sh_registers;
		for (unsigned i = 0; r && i + 1 < h->num_sh_registers; i++) {
			if (r[i].offset != lo_off)
				continue;
			if (r[i + 1].offset != lo_off + 1)
				shader_stop("the program register's high half is not next to it", h);
			if (r[i].value != 0 || (r[i + 1].value & 0xffu) != 0)
				shader_stop("the header's program address is not 0 (overwrite or offset: not known)", h);
			r[i].value = (uint32_t)(base >> 8);
			r[i + 1].value = (r[i + 1].value & ~0xffu) | (uint32_t)(base >> 40 & 0xffu);
			patched = 1;
			break;
		}
		if (!patched)
			shader_stop("no program register for the shader's type", h);
	}

	if (dump_raw)
		dump_shader(h, dump_raw);
	unsigned n = __atomic_fetch_add(&g_shaders, 1, __ATOMIC_RELAXED);
	if (n < 64)
		printf("[agc] shader %u: type %u, %u bytes of code at %p, target %#x, %u CX / %u SH registers, "
		       "%u in / %u out semantics, scratch %u dw%s\n",
		       n, h->type, h->shader_size, (const void *)code, h->target, h->num_cx_registers,
		       h->num_sh_registers, h->num_input_semantics, h->num_output_semantics,
		       h->scratch_size_dw_per_thread, patched ? "" : ", no program register");
	if (n < 64)
		log_sh(h);
	if (n < 64 && (h->type == 4 || h->type == 5)) {
		/* where the front half jumps to the back half (observation for the spec) */
		const volatile uint32_t *w = code;
		unsigned at = ~0u;
		for (unsigned i = 0; i < h->shader_size / 4; i++)
			if (w[i] == 0xbe802006u || w[i] == 0xbefd2106u)
				at = i;
		if (at != ~0u)
			printf("[agc]   front half: %#x (s_setpc / s_swappc to s[6:7]) at byte %#x of %#x\n", w[at], at * 4,
			       h->shader_size);
		else
			printf("[agc]   front half: no jump to s[6:7] in its code\n");
	}
	*dst = h;
	return 0;
}

/* for the tests: how many shaders were created */
unsigned ariel_agc_shader_count(void)
{
	return g_shaders;
}

/*
 * sceAgcCreatePrimState(cxRegs[2], ucRegs[3], hs, gs, primType): the two context and three uconfig
 * registers that go with a geometry shader and a primitive type, for the title to write. The facts and
 * their sources: research/clean-room/agc-shader-facts.md, F1 to F9.
 *
 * The arguments and the shader types (hs none or 3, gs 2) are those the titles' own inline wrappers
 * test before the call (title A eboot.bin+0x3a5660, title D +0x4ec0); Kyty 4733b7e has the same call
 * (Graphics.cpp:1606). The types are not tested again here. A shader's specials block holds {offset,
 * value} pairs (Kyty Shader.h:947-956; the titles' own headers carry these register offsets there):
 * 0x00 GE_CNTL, 0x08 VGT_SHADER_STAGES_EN, 0x20 VGT_GS_OUT_PRIM_TYPE, 0x28 GE_USER_VGPR_EN.
 *
 *   cx[0]  the stages. The register has a bit or field for each stage of the whole pipeline (mesa
 *          gfx10.json), so a hull shader's half is OR-ed in.
 *   cx[1]  VGT_GS_OUT_PRIM_TYPE. A geometry program (GS_EN) declares its own output: its pair. Without
 *          one a tessellated draw's output comes from the tessellator, and the hull header carries it:
 *          the hull's pair. With neither, the output follows the input: output_of_type() below. RADV
 *          decides the same way (mesa 26.2.6 radv_cmd_buffer.c:2098-2118).
 *   uc[0]  GE_CNTL, the shader's, with VERT_GRP_SIZE lowered by the GFX10 rule (vert_grp_rule below:
 *          Ariel's, not the console's).
 *   uc[1]  GE_USER_VGPR_EN: the hull shader's when there is one (inference: the vertex stage in front
 *          of it takes the user VGPRs; title D's tessellated draws ran with it).
 *   uc[2]  VGT_PRIMITIVE_TYPE = primType.
 * Pairs are copied with the offsets the header stores.
 *
 * Neither array: nothing to fill, 0 (Ariel's choice). Stops, the console's answer being in no source:
 * no geometry shader or no specials; a hull shader without specials; a hull shader whose stages turn
 * on a geometry program the geometry shader's own do not (that header contradicts itself; none seen).
 */
#define VGT_GS_OUT_PRIM_TYPE 0x29bu     /* context; mesa gfx10.json 0x28a6c */
#define VGT_PRIMITIVE_TYPE   0x242u     /* uconfig; 0x30908 */
#define VGT_STAGES_GS_EN     (1u << 5)
#define VGT_STAGES_HS_EN     (1u << 2)
#define VGT_STAGES_PRIMGEN_EN (1u << 13)
#define PRIM_FIELD           0x3fu      /* OUTPRIM_TYPE and PRIM_TYPE, bits 0-5 of the two registers */

/* the primitive types a draw can name (mesa gfx10.json VGT_DI_PRIM_TYPE; 8, 14 and 15 are unused) */
enum { DI_PT_NONE, DI_PT_POINTLIST, DI_PT_LINELIST, DI_PT_LINESTRIP, DI_PT_TRILIST, DI_PT_TRIFAN, DI_PT_TRISTRIP,
       DI_PT_2D_RECTANGLE, DI_PT_PATCH = 9, DI_PT_LINELIST_ADJ, DI_PT_LINESTRIP_ADJ, DI_PT_TRILIST_ADJ,
       DI_PT_TRISTRIP_ADJ, DI_PT_TRI_WITH_WFLAGS = 16, DI_PT_RECTLIST, DI_PT_LINELOOP, DI_PT_QUADLIST,
       DI_PT_QUADSTRIP, DI_PT_POLYGON };
/* what leaves the geometry stage on GFX10 (linux navi10_enum.h:14347-14355) */
enum { OUTPUT_POINTS, OUTPUT_LINES, OUTPUT_TRIANGLES, OUTPUT_RECTANGLES };

/*
 * The output primitive of a draw whose geometry stage has no program of its own. Points, lines and
 * triangles with their strips and adjacency forms: RADV's converter (mesa 26.2.6
 * radv_pipeline_graphics.h:199-223). The line loop: lines, as radv_cmd_buffer.c:7269-7277 counts its
 * vertices. Filled quads: RADV gives triangles. W flags and polygon: by their names. The 2D rectangle:
 * GFX10 has one rectangle output (GFX11's enum names that value RECT_2D). The rectangle list: that same
 * output when the primitive generator is on (NGG, PRIMGEN_EN, bit 13 of the stages), triangles without
 * it: RADV's "is_ngg ? V_028A6C_RECTLIST : V_028A6C_TRISTRIP" (radv_pipeline_graphics.h:216-217, no
 * chip condition in it; RECTLIST is 3 in gfx10.json:925-932 and in gfx103.json, 4 only from gfx11.json on).
 * The board has drawn it: RADV clears with this pair, and every judged pixel of the clears was right
 * (agc-shader-facts.md section 7, T1). No type, and a patch without
 * a hull shader, draw nothing: the register's default (Kyty Graphics.cpp:886); title G creates with
 * type 0 (eboot.bin+0x6c55d0) and sets the real one later. For the patch (type 9) RADV's converter
 * gives points; Ariel keeps 2, because with a hull shader the value is not used and without one there
 * is no surface to draw (agc-shader-facts.md section 2).
 * Stops: the numbers with no type behind them.
 */
static uint32_t output_of_type(uint32_t prim_type, uint32_t stages, const char *fn)
{
	switch (prim_type) {
	case DI_PT_POINTLIST:
		return OUTPUT_POINTS;
	case DI_PT_LINELIST:
	case DI_PT_LINESTRIP:
	case DI_PT_LINELOOP:
	case DI_PT_LINELIST_ADJ:
	case DI_PT_LINESTRIP_ADJ:
		return OUTPUT_LINES;
	case DI_PT_2D_RECTANGLE:
		return OUTPUT_RECTANGLES;
	case DI_PT_RECTLIST:
		return (stages & VGT_STAGES_PRIMGEN_EN) && !SHADER_MUT(33) ? OUTPUT_RECTANGLES : OUTPUT_TRIANGLES;
	case DI_PT_NONE:
	case DI_PT_PATCH:
	case DI_PT_TRILIST:
	case DI_PT_TRIFAN:
	case DI_PT_TRISTRIP:
	case DI_PT_TRILIST_ADJ:
	case DI_PT_TRISTRIP_ADJ:
	case DI_PT_TRI_WITH_WFLAGS:
	case DI_PT_QUADLIST:
	case DI_PT_QUADSTRIP:
	case DI_PT_POLYGON:
		return OUTPUT_TRIANGLES;
	}
	if (!SHADER_MUT(30)) {
		char msg[160];
		snprintf(msg, sizeof msg, "%s: primitive type %u: its output primitive is not known\n", fn, prim_type);
		ariel_stop(msg);
	}
	return OUTPUT_TRIANGLES;
}

struct agc_specials {
	struct agc_reg_pair ge_cntl;
	struct agc_reg_pair vgt_shader_stages_en;
	uint32_t unknown_10[4];
	struct agc_reg_pair vgt_gs_out_prim_type;
	struct agc_reg_pair ge_user_vgpr_en;
};
_Static_assert(__builtin_offsetof(struct agc_specials, vgt_gs_out_prim_type) == 0x20, "gs_out");
_Static_assert(__builtin_offsetof(struct agc_specials, ge_user_vgpr_en) == 0x28, "user_vgpr");

/* sceAgcCreatePrimState calls with a hull shader, for the run's summary */
static unsigned g_prim_hull_calls;

void ariel_agc_prim_state_report(void)
{
	const unsigned n = __atomic_load_n(&g_prim_hull_calls, __ATOMIC_RELAXED);
	if (n)
		printf("[run] sceAgcCreatePrimState: %u call(s) with a hull shader\n", n);
}

static const struct agc_reg_pair *find_cx(const struct agc_shader *gs, uint32_t offset)
{
	for (uint32_t i = 0; i < gs->num_cx_registers; i++)
		if (gs->cx_registers[i].offset == offset)
			return &gs->cx_registers[i];
	return NULL;
}

/*
 * The GFX10 VERT_GRP_SIZE rule (sdk/PROPOSAL-ge-cntl-vert-grp.md, 1A; docs/PS5-ALIGNMENT.md "Known
 * deviations"). On GFX10 the GE checks the ES vertex limit only after allocating a full GS
 * primitive, so a non-tessellated draw needs GE_CNTL.VERT_GRP_SIZE = VGT_GS_ONCHIP_CNTL.
 * ES_VERTS_PER_SUBGRP - 5 when ES_VERTS_PER_SUBGRP is not 256 and is above 5 (Mesa 26.2.4
 * radeonsi gfx/si_state_shaders.cpp:1300-1316; RADV radv_cmd_buffer.c:3282-3293, "Bug workaround
 * for a possible hang with non-tessellation cases"); gfx1013 is GFX10. The console's driver hands
 * the title the shader's own GE_CNTL (the specials pair, uc[0] below); Ariel lowers VERT_GRP_SIZE
 * there when it is above ES - 5, every other bit the title's. Only without a hull shader and HS_EN,
 * only when uc[0] is GE_CNTL (uconfig dword 0x25b) and the shader's context registers hold
 * VGT_GS_ONCHIP_CNTL (context 0x291); without that register the value is left and logged once.
 * Fields (gfx10.json): GE_CNTL VERT_GRP_SIZE bits 9-17; VGT_GS_ONCHIP_CNTL ES_VERTS_PER_SUBGRP bits
 * 0-10. The submission walk warns once for a draw whose GE_CNTL still breaks the rule (agc_submit.c,
 * vert_grp_check). Control: AGC_VERT_GRP_MUTATION 1 leaves the value unchanged (test_agc_shader_m35).
 */
#ifndef AGC_VERT_GRP_MUTATION
#define AGC_VERT_GRP_MUTATION 0
#endif
#define UC_GE_CNTL               0x25bu     /* uconfig dword; gfx10.json GE_CNTL 0x3096c */
#define VGT_GS_ONCHIP_CNTL       0x291u     /* context; gfx10.json 0x28a44 */
#define GE_CNTL_VERT_GRP_SHIFT   9u
#define GE_CNTL_VERT_GRP_MASK    (0x1ffu << GE_CNTL_VERT_GRP_SHIFT)
#define ONCHIP_ES_VERTS_MASK     0x7ffu

static pthread_mutex_t g_vert_grp_lock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t g_vert_grp_seen[16][2];        /* the (old, new) pairs logged; past 16 not logged */
static unsigned g_vert_grp_nseen, g_vert_grp_rewrites;
static int g_vert_grp_no_onchip;

/* the rewrites made so far (the tests) */
unsigned ariel_agc_vert_grp_rewrites(void)
{
	return __atomic_load_n(&g_vert_grp_rewrites, __ATOMIC_RELAXED);
}

static uint32_t vert_grp_rule(uint32_t ge_cntl, const struct agc_shader *hs, const struct agc_shader *gs,
			      uint32_t stages)
{
	if (hs || (stages & VGT_STAGES_HS_EN))
		return ge_cntl;
	const struct agc_reg_pair *onchip = gs->cx_registers ? find_cx(gs, VGT_GS_ONCHIP_CNTL) : NULL;
	if (!onchip) {
		if (!__atomic_exchange_n(&g_vert_grp_no_onchip, 1, __ATOMIC_RELAXED))
			printf("[agc] GE_CNTL %#x left: the geometry shader has no VGT_GS_ONCHIP_CNTL, the GFX10 "
			       "VERT_GRP_SIZE rule not applied (sdk/PROPOSAL-ge-cntl-vert-grp.md)\n", ge_cntl);
		return ge_cntl;
	}
	uint32_t es = onchip->value & ONCHIP_ES_VERTS_MASK;
	uint32_t vert = (ge_cntl & GE_CNTL_VERT_GRP_MASK) >> GE_CNTL_VERT_GRP_SHIFT;
	if (es == 256u || es <= 5u || vert <= es - 5u || AGC_VERT_GRP_MUTATION == 1)
		return ge_cntl;
	uint32_t fixed = (ge_cntl & ~GE_CNTL_VERT_GRP_MASK) | (es - 5u) << GE_CNTL_VERT_GRP_SHIFT;
	__atomic_add_fetch(&g_vert_grp_rewrites, 1, __ATOMIC_RELAXED);
	pthread_mutex_lock(&g_vert_grp_lock);
	unsigned k = 0;
	while (k < g_vert_grp_nseen && (g_vert_grp_seen[k][0] != ge_cntl || g_vert_grp_seen[k][1] != fixed))
		k++;
	int first = k == g_vert_grp_nseen && k < 16u;
	if (first)
		g_vert_grp_seen[g_vert_grp_nseen][0] = ge_cntl, g_vert_grp_seen[g_vert_grp_nseen++][1] = fixed;
	pthread_mutex_unlock(&g_vert_grp_lock);
	if (first)
		printf("[agc] GE_CNTL %#x -> %#x: VERT_GRP_SIZE = ES_VERTS_PER_SUBGRP - 5, the GFX10 rule "
		       "(sdk/PROPOSAL-ge-cntl-vert-grp.md)\n", ge_cntl, fixed);
	return fixed;
}

int sceAgcCreatePrimState(struct agc_reg_pair *cx, struct agc_reg_pair *uc, const struct agc_shader *hs,
			  const struct agc_shader *gs, uint32_t prim_type)
{
	ARIEL_CALL_HOT("%p, %p, %p, %p, %u", (void *)cx, (void *)uc, (const void *)hs, (const void *)gs, prim_type);
	if (!cx && !uc)
		return 0;
	if (!gs || !gs->specials)
		ariel_stop("sceAgcCreatePrimState: no geometry shader or no specials (the console's answer is not known)\n");
	if (hs && !hs->specials)
		ariel_stop("sceAgcCreatePrimState: a hull shader without specials (the console's answer is not known)\n");
	const struct agc_specials *sp = gs->specials, *hp = hs ? hs->specials : NULL;
	const uint32_t own = sp->vgt_shader_stages_en.value, hull = hp ? hp->vgt_shader_stages_en.value : 0u;
	if ((hull & ~own & VGT_STAGES_GS_EN) && !SHADER_MUT(29))
		ariel_stop("sceAgcCreatePrimState: GS_EN in the hull shader's stages and not in the geometry shader's (the "
			   "console's answer is not known)\n");
	if (cx) {
		cx[0] = sp->vgt_shader_stages_en;
		cx[0].value |= hull;
		if (own & VGT_STAGES_GS_EN)
			cx[1] = sp->vgt_gs_out_prim_type;
		else if (hp)
			cx[1] = hp->vgt_gs_out_prim_type;
		else
			cx[1] = (struct agc_reg_pair){ VGT_GS_OUT_PRIM_TYPE, output_of_type(prim_type, own, __func__) };
	}
	if (uc) {
		uc[0] = sp->ge_cntl;
		if (uc[0].offset == UC_GE_CNTL)
			uc[0].value = vert_grp_rule(uc[0].value, hs, gs, sp->vgt_shader_stages_en.value);
		uc[1] = hp ? hp->ge_user_vgpr_en : sp->ge_user_vgpr_en;
		uc[2].offset = VGT_PRIMITIVE_TYPE;
		uc[2].value = prim_type;
	}
	if (hp) {
		const unsigned call = __atomic_fetch_add(&g_prim_hull_calls, 1, __ATOMIC_RELAXED);
		if (call < 8)
			printf("[agc] prim state %u with a hull shader: primType %u, stages gs %#x | hs %#x, GS output gs %#x "
			       "hs %#x, hs GE_USER_VGPR_EN %#x\n", call, prim_type, own, hull, sp->vgt_gs_out_prim_type.value,
			       hp->vgt_gs_out_prim_type.value, hp->ge_user_vgpr_en.value);
	}
	return 0;
}

/*
 * sceAgcUpdatePrimState(cxRegs[2], ucRegs[3], primType): another primitive type in the arrays the
 * create call filled (title D eboot.bin+0x4ef0, title G +0x71e530, libSceJobManager.prx+0x9a10; title G
 * creates with type 0 and sets the real one here). Each register keeps the bits outside its 6-bit type
 * field. cx[1] follows the type only in a pipeline with neither a geometry program nor a hull shader:
 * the others take their output from the shaders (sceAgcCreatePrimState above). An array not passed is
 * left out. research/clean-room/agc-shader-facts.md F10.
 */
static void set_prim_field(struct agc_reg_pair *pair, uint32_t type)
{
	const uint32_t field = SHADER_MUT(31) ? 0x7u : PRIM_FIELD;
	pair->value = (pair->value & ~field) | (type & field);
}

int sceAgcUpdatePrimState(struct agc_reg_pair *cx, struct agc_reg_pair *uc, uint32_t prim_type)
{
	ARIEL_CALL_HOT("%p, %p, %u", (void *)cx, (void *)uc, prim_type);
	if (uc)
		set_prim_field(&uc[2], prim_type);
	if (cx && !(cx[0].value & (VGT_STAGES_GS_EN | VGT_STAGES_HS_EN)))
		set_prim_field(&cx[1], output_of_type(prim_type, cx[0].value, __func__));
	return 0;
}

/*
 * sceAgcGetGsPrimPayload(payload, gs) (NID ICkECTBxrMw; titles A and C, from libSceJobManager.prx,
 * whose wrapper +0x9c10 answers 0x8a6c000a for no shader and 0x8a6c003c for a type other than 2
 * before it jumps here): the bytes of a GS primitive payload. SPI_SHADER_IDX_FORMAT's (context 0x1c2,
 * mesa gfx10.json 0x28708) IDX0_EXPORT_FORMAT, bits 0-3, is 2 for two 32-bit components: 8 bytes. Any
 * other format, or no such register: 0 (rank 6: one emulator's behaviour, no other source). The
 * context pairs are register writes in order, so of a repeated register the last is what the chip
 * would hold (no shader seen repeats it). research/clean-room/agc-shader-facts.md F11.
 * Stops, the console's code being in no source: no array, no shader, a register count without a table.
 */
#define SPI_SHADER_IDX_FORMAT 0x1c2u

#define IDX0_FORMAT_2COMP     2u

int sceAgcGetGsPrimPayload(uint32_t *payload, const struct agc_shader *gs)
{
	ARIEL_CALL_HOT("%p, %p", (void *)payload, (const void *)gs);
	if (!payload || !gs)
		ariel_stop("sceAgcGetGsPrimPayload: no payload or no shader (the console's answer is not known)\n");
	const unsigned writes = gs->num_cx_registers;
	if (writes && !gs->cx_registers)
		ariel_stop("sceAgcGetGsPrimPayload: context registers counted but no table\n");
	uint32_t held = 0;
	int found = 0;
	for (unsigned i = 0; i < writes; i++) {
		if (gs->cx_registers[i].offset != SPI_SHADER_IDX_FORMAT || (SHADER_MUT(28) && found))
			continue;
		held = gs->cx_registers[i].value;
		found = 1;
	}
	*payload = (held & 0xfu) == IDX0_FORMAT_2COMP ? 2u * sizeof(uint32_t) : 0u;
	return 0;
}

/*
 * sceAgcGetGsOversubscription(regs[2], gs, budget, factor) (NID NKIzURsgV7I; titles A and C, from
 * libSceJobManager.prx). Fills regs[0] GE_PC_ALLOC (uconfig 0x260, gfx10.json 0x30980: OVERSUB_EN
 * 0, NUM_PC_LINES 1-10) and regs[1] SPI_SHADER_PGM_RSRC4_GS (SH 0x81, 0xb204: LATE_ALLOC_GS 16-22):
 * how far the GS may run ahead of the parameter cache. JobManager's wrapper (+0x9bc0) answers
 * 0x8a6c000a for no array or no shader, 0x8a6c000b for a budget below -1 (signed) or a factor
 * outside [0, 2.0] (NaN too), 0x8a6c0008 for a shader of a type other than 2, and only then jumps
 * here.
 *
 * Budget 0: both 0; budget 0xffffffff: 0x7ff and 0x7f0000, each field at its largest. Any other budget:
 * ariel_agc_oversub_values() below, from five of the shader's context registers and its stages.
 */
#define GE_PC_ALLOC              0x260u
#define SPI_SHADER_PGM_RSRC4_GS  0x081u
#define SPI_VS_OUT_CONFIG        0x1b1u
#define GE_MAX_OUTPUT_PER_SUBGRP 0x1ffu
#define PA_CL_VS_OUT_CNTL        0x207u
#define GE_NGG_SUBGRP_CNTL       0x2d3u
#define VGT_STAGES_GS_W32        (1u << 22)

/*
 * The arithmetic (research/clean-room/agc-shader-facts.md section 3, F12 and F13; register fields: mesa
 * gfx10.json). Everything is counted in vertices that fit at once. Two things hold them back:
 *   - the parameter cache: 1024 lines on this chip (mesa pc_lines), and NUM_PC_LINES can add up to
 *     1024; a line takes a pair of a vertex's parameters (inference), so there is room for 2048
 *     parameters, 4096 with oversubscription. NO_PC_EXPORT: 2048 vertices either way (rank 6);
 *   - the exports: 128, and 382 with late allocation, over the position exports, times 4. Rank 6: one
 *     emulator's numbers, no other source.
 * Both are shared out in whole subgroups. A subgroup needs a lane for each vertex and each primitive it
 * can put out, since "1 invocation can only output up to 1 vertex and 1 primitive" (mesa 26.2.6
 * ac_shader_util.c:888-904 ac_compute_ngg_workgroup_size), so the larger count sets its waves. The
 * rounding down for wave64 is rank 6; never no wave, since a subgroup that runs takes one.
 */
#define LINES_MAX          1024u        /* what NUM_PC_LINES can add; also the most vertices aimed at */
#define LATE_ALLOC_MAX     127u         /* LATE_ALLOC_GS, 7 bits */
#define PC_ALLOC_OF(lines) (1u | ((lines) - 1u) << 1)   /* OVERSUB_EN; NUM_PC_LINES is the count less one */

/* vertices that fit: without oversubscription, and with all of it */
struct vertex_room {
	uint32_t plain, stretched;
};

/* bits first..last of a register */
static uint32_t reg_bits(uint32_t value, unsigned first, unsigned last)
{
	return value >> first & ((2u << (last - first)) - 1u);
}

static uint32_t least(uint32_t a, uint32_t b)
{
	return b < a ? b : a;
}

/* a capacity in whole subgroups of `units` x 32 vertices, each running `waves` waves */
static struct vertex_room share_out(uint32_t plain, uint32_t stretched, uint32_t units, uint32_t waves)
{
	return (struct vertex_room){ plain / units * waves, stretched / units * waves };
}

/* how far into the stretch `target` lies, on a scale of `full` */
static uint32_t stretch_part(struct vertex_room room, uint32_t target, uint32_t full)
{
	return least((target - room.plain) * full / (room.stretched - room.plain), full);
}

void ariel_agc_oversub_values(uint32_t onchip, uint32_t ngg, uint32_t vs_out, uint32_t pa_out, uint32_t max_out,
			      uint32_t stages, uint32_t budget, float factor, uint32_t out[2])
{
	const int wave64 = !(stages & VGT_STAGES_GS_W32);
	/* in units of 32: GE_MAX_OUTPUT_PER_SUBGROUP; GS_PRIMS_PER_SUBGRP x PRIM_AMP_FACTOR */
	const uint32_t vertices = (reg_bits(max_out, 0, 9) + 31u) / 32u;
	const uint32_t primitives = (reg_bits(onchip, 11, 21) * reg_bits(ngg, 0, 8) + 31u) / 32u;
	uint32_t waves = SHADER_MUT(1) ? least(vertices, primitives) : vertices > primitives ? vertices : primitives;
	if (wave64 && !SHADER_MUT(2))
		waves /= 2u;
	if (waves == 0 && !SHADER_MUT(3))
		waves = 1u;

	/* VS_EXPORT_COUNT (bits 1-5) is the count less one; without its low bit, the pairs less one */
	const uint32_t parameters = 2u * (reg_bits(vs_out, 2, 5) + 1u);
	const struct vertex_room cache = reg_bits(vs_out, 7, 7)                 /* NO_PC_EXPORT */
		? share_out(2048u, 2048u, vertices, waves)
		: share_out(2048u / parameters, 4096u / parameters, vertices, waves);
	/* the position, and the MISC, CCDIST0 and CCDIST1 vectors PA_CL_VS_OUT_CNTL turns on */
	const uint32_t positions = 1u + reg_bits(pa_out, 21, 21) + reg_bits(pa_out, 22, 22) + reg_bits(pa_out, 23, 23);
	const struct vertex_room exports = share_out(128u / positions * 4u, 382u / positions * 4u, vertices, waves);

	const uint32_t base = least(cache.plain, exports.plain);
	const uint32_t top = least(least(cache.stretched, exports.stretched),
				   least(budget / (wave64 ? 64u : 32u), LINES_MAX));
	const uint32_t target = top > base ? base + (uint32_t)(factor * (float)(top - base)) : base;
	out[0] = out[1] = 0;
	if (target == base)
		return;
	if (target < exports.plain) {   /* only the parameter cache is in the way */
		const uint32_t lines = stretch_part(cache, target, LINES_MAX);
		out[0] = PC_ALLOC_OF(lines ? lines : 1u);
		out[1] = LATE_ALLOC_MAX << 16;
	} else {
		out[0] = PC_ALLOC_OF(LINES_MAX);
		out[1] = stretch_part(exports, target, LATE_ALLOC_MAX) << 16;
	}
}

int sceAgcGetGsOversubscription(struct agc_reg_pair *regs, const struct agc_shader *gs, uint32_t budget, float factor)
{
	ARIEL_CALL_HOT("%p, %p, %#x, %g", (void *)regs, (const void *)gs, budget, (double)factor);
	if (!regs)
		ariel_stop("sceAgcGetGsOversubscription: no register array (the console's answer is not known)\n");
	regs[0].offset = GE_PC_ALLOC;
	regs[0].value = 0;
	regs[1].offset = SPI_SHADER_PGM_RSRC4_GS;
	regs[1].value = 0;
	if (budget == 0)
		return 0;
	if (budget == 0xffffffffu) {
		regs[0].value = 0x7ffu;
		regs[1].value = 0x7fu << 16;
		return 0;
	}
	if (!gs || !gs->cx_registers || !gs->specials)
		ariel_stop("sceAgcGetGsOversubscription: no shader, context registers or specials\n");
	if (!(factor >= 0.0f && factor <= 2.0f))   /* JobManager's wrapper refuses the rest, NaN too */
		ariel_stop("sceAgcGetGsOversubscription: a factor outside [0, 2.0]\n");
	const struct agc_reg_pair *onchip = find_cx(gs, VGT_GS_ONCHIP_CNTL), *ngg = find_cx(gs, GE_NGG_SUBGRP_CNTL),
				  *vs_out = find_cx(gs, SPI_VS_OUT_CONFIG), *pa_out = find_cx(gs, PA_CL_VS_OUT_CNTL),
				  *max_out = find_cx(gs, GE_MAX_OUTPUT_PER_SUBGRP);
	if (!onchip || !ngg || !vs_out || !pa_out || !max_out)
		ariel_stop("sceAgcGetGsOversubscription: the shader lacks one of the five context registers read\n");
	if (!(max_out->value & 0x3ffu))
		ariel_stop("sceAgcGetGsOversubscription: GE_MAX_OUTPUT_PER_SUBGROUP is 0\n");
	uint32_t stages = ((const struct agc_specials *)gs->specials)->vgt_shader_stages_en.value;
	uint32_t values[2];
	ariel_agc_oversub_values(onchip->value, ngg->value, vs_out->value, pa_out->value, max_out->value, stages, budget,
				 factor, values);
	regs[0].value = values[0];
	regs[1].value = values[1];
	return 0;
}

/*
 * sceAgcSetShaderInstrumentation(flags) / sceAgcGetShaderInstrumentation() (NIDs RTpj-tIlvZc,
 * SwI6QxqwAC0; titles A and C, from libSceJobManager.prx: +0x5b20 jumps to the setter, +0x5b30
 * returns the getter's bit 0; title D eboot.bin+0x4cc0 / +0x4cd0 and title G +0x71df20 / +0x71df34 use
 * the pair the same way): the title reads back what it set, so the value is kept as it is. Nothing in
 * Ariel reads it (no shader instrumentation on the board); the first calls are logged.
 */
static uint32_t g_shader_instrumentation;

int sceAgcSetShaderInstrumentation(uint32_t flags)
{
	ARIEL_CALL("%#x", flags);
	__atomic_store_n(&g_shader_instrumentation, flags, __ATOMIC_RELAXED);
	return 0;
}

uint32_t sceAgcGetShaderInstrumentation(void)
{
	ARIEL_CALL_HOT("");
	return __atomic_load_n(&g_shader_instrumentation, __ATOMIC_RELAXED);
}

/*
 * The interpolant mapping: sceAgcCreateInterpolantMapping_10000(regs[32], gs, ps),
 * sceAgcUpdateInterpolantMapping_10000 and sceAgcCreateInterpolantMapping_0100 (the older SDK's form,
 * title B). One SPI_PS_INPUT_CNTL_n pair for each pixel-shader input, wiring it to the output of the
 * same semantic in the producing stage. Rules: research/clean-room/av-agc/shader-functions.md 3.3 as amended by
 * agc-shader-facts.md F16 to F19: the fields are the register's (mesa gfx10.json), and RADV uses the
 * same ones for the slot, the defaults, flat and f16 (mesa 26.2.6 radv_cmd_buffer.c:3657-3695). RADV
 * differs in two points: it sets ATTR0_VALID for an input of the high half alone too ("These must be
 * set even if only the high 16 bits are used"), and it never uses the second attribute's default
 * (USE_DEFAULT_ATTR1, DEFAULT_VAL_ATTR1). The slot and flat are Kyty's too
 * (Graphics.cpp:1640-1698). Rank 6, one emulator's behaviour alone: how _10000 treats an input of the
 * high half alone, the identity tail, and the _0100 form's differences from _10000.
 *
 * A create form fills all 32 entries, those past the inputs with their own number (the identity),
 * and with no pixel shader the identity alone; the update form writes the inputs' entries only.
 * The offsets are SPI_PS_INPUT_CNTL_0 + n (context 0x191 + n): the title hands the array to
 * sceAgcDcbSetCxRegistersIndirect and the board's CP reads it relative to the context space (run
 * 20261107-213039-phase3); Kyty writes the same.
 */
#define INTERPOLANTS         32u
#define SPI_PS_INPUT_CNTL_0  CONTEXT_REG(0x28644u)

/* SPI_PS_INPUT_CNTL_n (mesa gfx10.json) */
#define CNTL_OFFSET_DEFAULT      (1u << 5)              /* OFFSET bit 5: the default, no producer slot */
#define CNTL_DEFAULT_VAL(x)      ((x) << 8)
#define CNTL_FLAT_SHADE          (1u << 10)
#define CNTL_FP16_INTERP_MODE    (1u << 19)
#define CNTL_USE_DEFAULT_ATTR1   (1u << 20)
#define CNTL_DEFAULT_VAL_ATTR1(x) ((x) << 21)
#define CNTL_ATTR_VALID(halves)  ((halves) << 24)       /* ATTR0_VALID, ATTR1_VALID: low half, high half */

/* the semantic word of an input or an output (Kyty Shader.h:958-972); a slot is OFFSET's bits 0-4 */
#define SEM_NAME(w)          ((w) & 0xffu)
#define SEM_SLOT(w)          ((w) >> 8 & 0x1fu)
#define SEM_HALVES(w)        ((w) >> 20 & 3u)           /* f16: HALF_LOW, HALF_HIGH; 0 a 32-bit value */
#define SEM_FLAT             (1u << 22)
#define SEM_CUSTOM           (1u << 24)
#define SEM_DEFAULT(w)       ((w) >> 28 & 3u)
#define SEM_DEFAULT_HIGH(w)  ((w) >> 30)
#define HALF_LOW             1u
#define HALF_HIGH            2u

enum mapping_form { FORM_0100, FORM_10000 };

/* the outputs of the producing stage by semantic: where the first one of each name lies, + 1 */
struct output_index {
	const uint32_t *words;
	uint16_t at[256];
};

static void index_outputs(struct output_index *x, const struct agc_shader *producer)
{
	memset(x->at, 0, sizeof x->at);
	x->words = producer->output_semantics;
	for (unsigned i = producer->num_output_semantics; i-- > 0;) {   /* backwards: the first one stays */
		const unsigned name = SEM_NAME(x->words[i]);
		if (!SHADER_MUT(4) || !x->at[name])
			x->at[name] = (uint16_t)(i + 1u);
	}
}

/* an f16 input: `halves` it reads, `made` those of them its producer writes */
static uint32_t cntl_f16(uint32_t in, uint32_t halves, uint32_t made, enum mapping_form form)
{
	/* the half OFFSET stands for: the low one, but in the _10000 form an input of the high half
	 * alone; then there is no second attribute to give a default to */
	const int high_only = form == FORM_10000 && halves == HALF_HIGH && !SHADER_MUT(7);
	uint32_t v = CNTL_FP16_INTERP_MODE | CNTL_ATTR_VALID(halves) | CNTL_DEFAULT_VAL_ATTR1(SEM_DEFAULT_HIGH(in));
	/* DEFAULT_VAL is attribute 0's default, DEFAULT_VAL_ATTR1 attribute 1's; attribute 0 is the low
	 * half. Where OFFSET stands for the high half, its default is the high one. */
	v |= CNTL_DEFAULT_VAL(high_only || (SHADER_MUT(6) && form == FORM_10000) ? SEM_DEFAULT_HIGH(in) : SEM_DEFAULT(in));
	if (!(made & (high_only ? HALF_HIGH : HALF_LOW)))
		v |= CNTL_OFFSET_DEFAULT;
	if (!high_only && !(made & HALF_HIGH) && !SHADER_MUT(8))
		v |= CNTL_USE_DEFAULT_ATTR1;
	return v;
}

static uint32_t input_cntl(uint32_t in, const struct output_index *x, enum mapping_form form)
{
	const unsigned found = x->at[SEM_NAME(in)];
	const uint32_t out = found ? x->words[found - 1u] : 0u;
	const uint32_t halves = SEM_HALVES(in);
	uint32_t v;
	if (halves)
		v = cntl_f16(in, halves, halves & SEM_HALVES(out), form);
	else
		v = CNTL_DEFAULT_VAL(SEM_DEFAULT(in)) |
		    (!found || ((in & SEM_CUSTOM) && !SHADER_MUT(5)) ? CNTL_OFFSET_DEFAULT : 0u);
	if (found)
		v |= SEM_SLOT(out);
	if ((found || SHADER_MUT(9)) && (in & (SEM_FLAT | SEM_CUSTOM)))
		v |= CNTL_FLAT_SHADE;
	return v;
}

/* what is wrong with a shader's table of outputs or inputs; NULL when it can be read */
static const char *outputs_fault(const struct agc_shader *producer)
{
	return producer->num_output_semantics && !producer->output_semantics ? "outputs counted but no table" : NULL;
}

static const char *inputs_fault(const struct agc_shader *ps)
{
	if (ps->num_input_semantics > INTERPOLANTS)
		return "more than 32 inputs";
	return ps->num_input_semantics && !ps->input_semantics ? "inputs counted but no table" : NULL;
}

static void mapping_stop(const char *fn, const char *why)
{
	char msg[160];
	snprintf(msg, sizeof msg, "%s: %s (the console's answer is not known)\n", fn, why);
	ariel_stop(msg);
}

/* the inputs' entries; returns how many */
static uint32_t map_inputs(struct agc_reg_pair *regs, const struct agc_shader *producer, const struct agc_shader *ps,
			   enum mapping_form form, const char *fn)
{
	const char *why = inputs_fault(ps);
	if (!why && producer && !(SHADER_MUT(24) && !ps->num_input_semantics))
		why = outputs_fault(producer);
	if (!why && !producer && ps->num_input_semantics)
		why = "inputs with no producing shader";
	if (why)
		mapping_stop(fn, why);
	const uint32_t n = ps->num_input_semantics;
	if (!n)
		return 0;
	struct output_index x;
	index_outputs(&x, producer);
	for (uint32_t i = 0; i < n; i++) {
		regs[i].offset = SPI_PS_INPUT_CNTL_0 + i;
		regs[i].value = input_cntl(ps->input_semantics[i], &x, form);
	}
	return n;
}

static int create_mapping(struct agc_reg_pair *regs, const struct agc_shader *producer, const struct agc_shader *ps,
			  enum mapping_form form, const char *fn)
{
	if (!regs)
		mapping_stop(fn, "no register array");
	for (uint32_t i = ps ? map_inputs(regs, producer, ps, form, fn) : 0u; i < INTERPOLANTS; i++) {
		regs[i].offset = SPI_PS_INPUT_CNTL_0 + i;
		regs[i].value = i;
	}
	return 0;
}

int sceAgcCreateInterpolantMapping_10000(struct agc_reg_pair *regs, const struct agc_shader *gs,
					 const struct agc_shader *ps)
{
	ARIEL_CALL_HOT("%p, %p, %p", (void *)regs, (const void *)gs, (const void *)ps);
	return create_mapping(regs, gs, ps, FORM_10000, __func__);
}

int sceAgcCreateInterpolantMapping_0100(struct agc_reg_pair *regs, const struct agc_shader *gs,
					const struct agc_shader *ps)
{
	ARIEL_CALL_HOT("%p, %p, %p", (void *)regs, (const void *)gs, (const void *)ps);
	return create_mapping(regs, gs, ps, FORM_0100, __func__);
}

int sceAgcUpdateInterpolantMapping_10000(struct agc_reg_pair *regs, const struct agc_shader *gs,
					 const struct agc_shader *ps)
{
	ARIEL_CALL_HOT("%p, %p, %p", (void *)regs, (const void *)gs, (const void *)ps);
	if (!regs || !ps)
		mapping_stop(__func__, "no register array or no pixel shader");
	if (SHADER_MUT(10))
		return create_mapping(regs, gs, ps, FORM_10000, __func__);
	map_inputs(regs, gs, ps, FORM_10000, __func__);
	return 0;
}

/*
 * sceAgcLinkShaders(context[34], primitive[3], reserved, vertex, pixel, primitiveType) (title H,
 * eboot.bin+0x2724c5, which takes any answer but 0 as a failure; AnyPS5 6c1efc7 alone describes it):
 * the registers that join a geometry stage and a pixel shader, in one call. context[0-1] and
 * primitive[0-2] are what sceAgcCreatePrimState gives without a hull shader, context[2-33] the _0100
 * interpolant mapping. A call it cannot link is answered INVALID_SHADER_PROGRAM and nothing is
 * written; an answer of the two other than 0 is handed back the same way.
 */
#define GRAPHICS5_ERROR_INVALID_SHADER_PROGRAM ((int)0x8a6c0005u)
#define GRAPHICS5_ERROR_INVALID_SHADER_HALVES  ((int)0x8a6c0008u)

static int linkable(const struct agc_shader *vertex, const struct agc_shader *pixel)
{
	if (!vertex || vertex->type != KIND_GEOMETRY || outputs_fault(vertex))
		return 0;
	return !pixel || ((pixel->type == KIND_PIXEL || SHADER_MUT(11)) && !inputs_fault(pixel));
}

int sceAgcLinkShaders(struct agc_reg_pair *context, struct agc_reg_pair *primitive, const void *reserved,
		      const struct agc_shader *vertex, const struct agc_shader *pixel, uint32_t primitiveType)
{
	ARIEL_CALL_HOT("%p, %p, %p, %p, %p, %u", (void *)context, (void *)primitive, reserved, (const void *)vertex,
		       (const void *)pixel, primitiveType);
	if (!context || !primitive || (reserved && !SHADER_MUT(12)) || !linkable(vertex, pixel))
		return GRAPHICS5_ERROR_INVALID_SHADER_PROGRAM;
	struct {
		struct agc_reg_pair prim[2], inputs[INTERPOLANTS];
	} cx;
	struct agc_reg_pair uc[3];
	int answer = sceAgcCreatePrimState(cx.prim, uc, NULL, vertex, primitiveType);
	if (answer == 0)
		answer = SHADER_MUT(13) ? sceAgcCreateInterpolantMapping_10000(cx.inputs, vertex, pixel)
					: sceAgcCreateInterpolantMapping_0100(cx.inputs, vertex, pixel);
	if (answer != 0)
		return answer;
	_Static_assert(sizeof cx == 34 * sizeof *context, "34 context pairs");
	memcpy(context, &cx, sizeof cx);
	memcpy(primitive, uc, sizeof uc);
	return 0;
}

/* the room a fusion needs, as the size import answers it */
struct fusion_room {
	uint64_t size, align;
};

/*
 * sceAgcFuseShaderHalves_0200(result, front, back, room) and sceAgcGetFusedShaderSize_0080(dst,
 * front, back) (titles A, B and C): one whole geometry or hull stage out of its two halves. AnyPS5
 * 6c1efc7 alone describes the imports; the callers' wrappers test for INVALID_SHADER_HALVES. No code
 * is joined or moved (docs/DECISIONS.md 2026-11-12): the front half jumps to the back half, both stay
 * where sceAgcCreateShader bound them, and `room` holds the result's registers only: 8 bytes for
 * each SH register of the back half, 4-byte aligned, which is what the size import answers.
 *
 * The halves of a pair (4 with 6, 5 with 7) must run at one wave size (GS_W32_EN or HS_W32_EN of
 * each half's VGT_SHADER_STAGES_EN); anything else is refused and nothing is written.
 *
 * The result is the back half's header and registers with what the front half needs. One wave runs
 * both, the front half first, so its start is the front half's and its allocation the larger of the
 * two; g_fusions has the fields (mesa gfx10.json), Ariel's own reading of what they mean:
 *   - the program address is the front half's; the back half's own pair (PGM_LO_GS / _HS) keeps
 *     the address its creation wrote;
 *   - the user data the wave starts with (USER_SGPR, its MSB) and, for geometry, OC_LDS_EN (the ES
 *     part's) are the front half's;
 *   - VGPRS, the VGPR component counts and SHARED_VGPR_CNT are the larger, so that the
 *     allocation holds each half's own registers plus the shared ones it was compiled for. That
 *     shared VGPRs still work when the halves' VGPRS differ (they are numbered after the wave's own)
 *     is not shown on the board;
 *   - the scratch size is the larger, but RSRC2's SCRATCH_EN stays the back half's: a front half that
 *     has it set over a back half that does not stops by name (whether the console sets the bit is
 *     not known);
 *   - every other field and register is the back half's, SPI_SHADER_PGM_CHKSUM_* included.
 * Not run on the board yet: no title has fused in a board run.
 *
 * sceAgcFuseShaderHalves(result, front, back, room) (title I, SDK 1.00) is the form before it: the
 * title's one call site passes the same four arguments, `room` of the size sceAgcGetFusedShaderSize_0080
 * answered, and compares with the same 0x8a6c0008. The merge is the same here. What differs is the
 * result's user_data: the older form leaves the front half's (from the libSceAgc module of a backup
 * alone; the title clears the field itself: research/libSceAgc-spec/fusion-and-pixel-pipe-stat.md).
 */
#define VGT_STAGES_HS_W32    (1u << 21)

struct merged_field {
	uint16_t reg;           /* an SH register both halves must have */
	uint8_t lsb, width;
	uint8_t larger;         /* the larger of the halves' values; else the front half's */
};

static const struct fusion {
	uint8_t front, back, whole;
	uint32_t wave32;        /* the stages bit both halves must agree on */
	struct merged_field fields[7];
} g_fusions[] = {
	{ KIND_GEOMETRY_FRONT, KIND_GEOMETRY_BACK, KIND_GEOMETRY, SHADER_MUT(21) ? VGT_STAGES_HS_W32 : VGT_STAGES_GS_W32, {
		{ SH_REG(0xb228u), 0, 6, !SHADER_MUT(14) },     /* SPI_SHADER_PGM_RSRC1_GS VGPRS */
		{ SH_REG(0xb228u), 29, 2, 1 },                  /*   GS_VGPR_COMP_CNT */
		{ SH_REG(0xb22cu), 1, 5, SHADER_MUT(15) },      /* SPI_SHADER_PGM_RSRC2_GS USER_SGPR */
		{ SH_REG(0xb22cu), 16, 2, 1 },                  /*   ES_VGPR_COMP_CNT */
		{ SH_REG(0xb22cu), 18, 1, SHADER_MUT(16) },     /*   OC_LDS_EN */
		{ SH_REG(0xb22cu), 27, 1, 0 },                  /*   USER_SGPR_MSB */
		{ SH_REG(0xb22cu), 28, 4, !SHADER_MUT(17) },    /*   SHARED_VGPR_CNT */
	} },
	{ KIND_HULL_FRONT, KIND_HULL_BACK, KIND_HULL, VGT_STAGES_HS_W32, {
		{ SH_REG(0xb428u), 0, 6, 1 },                   /* SPI_SHADER_PGM_RSRC1_HS VGPRS */
		{ SH_REG(0xb428u), 28, 2, 1 },                  /*   LS_VGPR_COMP_CNT */
		{ SH_REG(0xb42cu), 1, 5, SHADER_MUT(23) },      /* SPI_SHADER_PGM_RSRC2_HS USER_SGPR */
		{ SH_REG(0xb42cu), 27, 1, 0 },                  /*   USER_SGPR_MSB */
		{ SH_REG(0xb42cu), 28, 4, 1 },                  /*   SHARED_VGPR_CNT */
	} },
};

/* the fusion that makes one stage of these two; NULL when their types are no pair */
static const struct fusion *fusion_of(const struct agc_shader *front, const struct agc_shader *back)
{
	for (unsigned i = 0; i < sizeof g_fusions / sizeof g_fusions[0]; i++)
		if (front->type == g_fusions[i].front && back->type == g_fusions[i].back)
			return &g_fusions[i];
	return NULL;
}

/* the value of an SH register in a list of n; NULL when the list lacks it */
static uint32_t *sh_value(struct agc_reg_pair *list, unsigned n, uint32_t offset)
{
	for (unsigned i = 0; list && i < n; i++)
		if (list[i].offset == offset)
			return &list[i].value;
	return NULL;
}

/* what keeps two halves of a pair from being fused into `room`; NULL when nothing does */
static const char *fusion_fault(const struct fusion *f, const struct agc_shader *front, const struct agc_shader *back,
				const void *room)
{
	if (!room && f->whole == KIND_GEOMETRY)
		return "geometry halves with no room for the registers";
	for (const struct merged_field *m = f->fields; m < f->fields + 7 && m->width; m++)
		if (!sh_value(front->sh_registers, front->num_sh_registers, m->reg) ||
		    !sh_value(back->sh_registers, back->num_sh_registers, m->reg))
			return "a half without RSRC1 or RSRC2 of the stage";
	const uint32_t program = g_program_reg[f->whole];
	if (!sh_value(back->sh_registers, back->num_sh_registers, program) ||
	    !sh_value(back->sh_registers, back->num_sh_registers, program + 1u))
		return "a back half without the stage's program register pair";
	/* SCRATCH_EN, bit 0 of SPI_SHADER_PGM_RSRC2_GS and _HS (mesa gfx10.json) */
	const uint32_t rsrc2 = f->whole == KIND_GEOMETRY ? SH_REG(0xb22cu) : SH_REG(0xb42cu);
	if ((*sh_value(front->sh_registers, front->num_sh_registers, rsrc2) & 1u) &&
	    !(*sh_value(back->sh_registers, back->num_sh_registers, rsrc2) & 1u) &&
	    !SHADER_MUT(f->whole == KIND_GEOMETRY ? 25 : 26))
		return "a front half that uses scratch over a back half that does not (SCRATCH_EN)";
	return NULL;
}

static uint32_t stages_of(const struct agc_shader *h)
{
	return ((const struct agc_specials *)h->specials)->vgt_shader_stages_en.value;
}

/* the first 8 fusions and the first 8 refusals, a line each */
#define FUSIONS_LOGGED 8u

static void fusion_done(const struct agc_shader *front, const struct agc_shader *back, const struct agc_shader *whole,
			const struct fusion *f)
{
	static unsigned done;
	const unsigned n = __atomic_fetch_add(&done, 1, __ATOMIC_RELAXED);
	if (n >= FUSIONS_LOGGED)
		return;
	const uint32_t rsrc1 = f->fields[0].reg;        /* each row's first field is in RSRC1; RSRC2 is the next register */
	printf("[agc] fusion %u: types %u + %u -> %u, front code %p, back code %p, %u SH registers at %p, RSRC1 %#x, "
	       "RSRC2 %#x, scratch %u dwords\n", n, front->type, back->type, whole->type, (const void *)front->code,
	       (const void *)back->code, whole->num_sh_registers, (const void *)whole->sh_registers,
	       *sh_value(whole->sh_registers, whole->num_sh_registers, rsrc1),
	       *sh_value(whole->sh_registers, whole->num_sh_registers, rsrc1 + 1u), whole->scratch_size_dw_per_thread);
}

static int fusion_refused(const char *fn, const struct agc_shader *front, const struct agc_shader *back, const char *why)
{
	static unsigned refused;
	const unsigned n = __atomic_fetch_add(&refused, 1, __ATOMIC_RELAXED);
	if (n < FUSIONS_LOGGED)
		printf("[agc] fusion refused %u: %s, types %u + %u: %s\n", n, fn, front->type, back->type, why);
	return GRAPHICS5_ERROR_INVALID_SHADER_HALVES;
}

static void fusion_stop(const char *fn, const char *why)
{
	char msg[200];
	snprintf(msg, sizeof msg, "%s: %s\n", fn, why);
	ariel_stop(msg);
}

/* both forms, fn the one called; user_data: what the result's field gets */
static int fuse_halves(const char *fn, struct agc_shader *result, const struct agc_shader *front,
		       const struct agc_shader *back, void *room, void *user_data)
{
	const struct fusion *f = fusion_of(front, back);
	if (!f)
		return fusion_refused(fn, front, back, "not two halves of one stage");
	if (!front->specials || !back->specials)
		fusion_stop(fn, "a half without specials (the console's answer is not known)");
	if ((stages_of(front) ^ stages_of(back)) & f->wave32)
		return fusion_refused(fn, front, back, "the wave sizes differ");
	const char *why = fusion_fault(f, front, back, room);
	if (why) {
		char msg[160];
		snprintf(msg, sizeof msg, "%s (front type %u, back type %u)", why, front->type, back->type);
		fusion_stop(fn, msg);
	}

	/* built aside (result may be one of the halves) and copied as bytes: the header's 0x60, those after
	 * its last known field included */
	struct agc_shader whole;
	_Static_assert(sizeof whole == 0x60, "the shader header");
	memcpy(&whole, back, sizeof whole);
	const unsigned n = back->num_sh_registers;
	if (room) {
		whole.sh_registers = room;
		memmove(room, back->sh_registers, n * sizeof *whole.sh_registers);
	}
	for (const struct merged_field *m = f->fields; m < f->fields + 7 && m->width; m++) {
		const uint32_t mask = ((1u << m->width) - 1u) << m->lsb;
		const uint32_t theirs = *sh_value(front->sh_registers, front->num_sh_registers, m->reg) & mask;
		uint32_t *mine = sh_value(whole.sh_registers, n, m->reg);
		if (!m->larger || theirs > (*mine & mask))
			*mine = (*mine & ~mask) | theirs;
	}
	const uint64_t start = (uint64_t)(uintptr_t)(SHADER_MUT(18) ? back : front)->code;
	uint32_t *high = sh_value(whole.sh_registers, n, g_program_reg[f->whole] + 1u);
	*sh_value(whole.sh_registers, n, g_program_reg[f->whole]) = (uint32_t)(start >> 8);
	*high = (*high & ~0xffu) | (uint32_t)(start >> 40 & 0xffu);     /* MEM_BASE */

	whole.type = f->whole;
	if (!SHADER_MUT(19))
		whole.user_data = user_data;
	if (f->whole == KIND_GEOMETRY) {        /* its inputs are the vertex part's */
		whole.code = front->code;
		whole.input_semantics = front->input_semantics;
		whole.num_input_semantics = front->num_input_semantics;
	}
	if (whole.scratch_size_dw_per_thread < front->scratch_size_dw_per_thread &&
	    !SHADER_MUT(f->whole == KIND_GEOMETRY ? 20 : 27))
		whole.scratch_size_dw_per_thread = front->scratch_size_dw_per_thread;
	fusion_done(front, back, &whole, f);    /* before the copy: result may be one of the halves */
	memcpy(result, &whole, sizeof whole);
	return 0;
}

int sceAgcFuseShaderHalves_0200(struct agc_shader *result, const struct agc_shader *front, const struct agc_shader *back,
				void *room)
{
	ARIEL_CALL_HOT("%p, %p, %p, %p", (void *)result, (const void *)front, (const void *)back, room);
	if (!result || !front || !back)
		fusion_stop(__func__, "no result or no half (the titles' wrappers refuse these)");
	return fuse_halves(__func__, result, front, back, room, NULL);  /* what the wrappers leave there */
}

int sceAgcFuseShaderHalves(struct agc_shader *result, const struct agc_shader *front, const struct agc_shader *back,
			   void *room)
{
	ARIEL_CALL_HOT("%p, %p, %p, %p", (void *)result, (const void *)front, (const void *)back, room);
	if (!result || !front || !back)
		fusion_stop(__func__, "no result or no half (title I never passes one)");
	return fuse_halves(__func__, result, front, back, room, SHADER_MUT(32) ? NULL : (void *)front->user_data);
}

int sceAgcGetFusedShaderSize_0080(struct fusion_room *dst, const struct agc_shader *front,
				  const struct agc_shader *back)
{
	ARIEL_CALL_HOT("%p, %p, %p", (void *)dst, (const void *)front, (const void *)back);
	if (!dst || !front || !back)
		ariel_stop("sceAgcGetFusedShaderSize_0080: no destination or no half (the console's answer is not known)\n");
	if (!fusion_of(front, back))
		return fusion_refused(__func__, front, back, "not two halves of one stage");
	dst->size = back->num_sh_registers * sizeof(struct agc_reg_pair);
	dst->align = _Alignof(struct agc_reg_pair);
	return 0;
}
