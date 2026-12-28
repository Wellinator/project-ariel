// SPDX-License-Identifier: MIT
/*
 * Project Ariel - a title's v_interp_mov_f32 on the P10 / P20 slot of a FLAT_SHADE input
 * (sdk/PROPOSAL-flat-slot.md, approved 1A 2A 3A 4A). A deviation from the console, recorded in
 * docs/PS5-ALIGNMENT.md "Known deviations": the console's SPI gives P10 of a flat input the
 * provoking vertex's value (AnyPS5 accepts P10 with the last vertex provoking, P20 with the first,
 * and compiles both to the flat value); this chip's gives zero in P10 and P20 and the value in P0
 * (measured, docs/BOARD-FACTS/hardware-memory-raster.md "Rasterizer"). No register a process can write chooses the slot,
 * so the read itself is changed: in the program the title points the pixel shader at, each
 * v_interp_mov_f32 of P10 or P20 on an attribute whose SPI_PS_INPUT_CNTL is true flat at the
 * draw is rewritten to read P0, in the title's memory, before the buffer goes to the GPU.
 *
 * True flat: FLAT_SHADE set and OFFSET's bit 5 clear, (cntl & 0x420) == 0x400
 * (sdk/PROPOSAL-flat-slot-amendment1.md, 5A). FLAT_SHADE with that bit is a passthrough input
 * (Mesa radv_cmd_buffer.c offset_to_ps_input, "explicit": "force parameter cache to be read in
 * passthrough mode"): on gfx1013 its P0 / P10 / P20 give the raw v0 / v1 / v2, as the console's
 * (measured, docs/BOARD-FACTS/hardware-memory-raster.md "other kinds of input", uv-slots-pass), so
 * its reads are left as the title wrote them and it counts as not flat. Smooth (0) and a default
 * value (0x20 alone) are not flat either.
 *
 * When: the first draw of a buffer that points SPI_SHADER_PGM_LO_PS at a program with a flat input
 * (agc_submit.c's walk). The GPU has not run those words yet: no instruction cache holds the old
 * ones. A program is kept in a table by address with its first 8 dwords and the words rewritten;
 * other first dwords, or a rewritten word back on P10 / P20 (the title uploaded code there again),
 * make it a new program. A program whose reads were rewritten (flat) and is drawn later with that
 * attribute smooth, or the reverse, stops with a name (3A): the word would be wrong for one of the
 * two draws, and no title here does it. "Flat" here is always true flat (above): a read rewritten
 * at a true flat draw that meets a passthrough input later stops too (its P0 would give v0 where
 * the title reads v1). One exception (amendment 1, 6A as approved): the input later a default value
 * ((cntl & 0x420) == 0x20) and every rewritten read of it on a channel whose default constant is 0
 * passes, since a default gives the constant in P0 and 0 in P10 / P20 on gfx1013 (measured,
 * docs/BOARD-FACTS/hardware-memory-raster.md "other kinds of input", uv-slots-default1/-3), so the
 * rewritten word reads what the title's word read. The check runs only at a draw whose kind
 * changed and keeps nothing. An input with FP16_INTERP_MODE at a rewritten read is never
 * classified: it stops, named. An fp16 input keeps 1A as before amendment 1: FLAT_SHADE alone
 * makes it flat, whatever OFFSET's bit 5 (there "a half not produced").
 *
 * VINTRP (LLVM SIInstrFormats.td VINTRPe, checked with llvm-mc -mcpu=gfx1013 -show-encoding):
 * [31:26] 0x32, [25:18] VDST, [17:16] op (0 p1, 1 p2, 2 mov), [15:10] ATTR, [9:8] ATTRCHAN,
 * [7:0] VSRC = the slot of a mov (0 P10, 1 P20, 2 P0): "v_interp_mov_f32 v8, p10, attr3.w" is
 * 0xc8220f00, its p0 form 0xc8220f02. ATTR is the pixel shader's input n, the one
 * SPI_PS_INPUT_CNTL_n describes (context 0x191 + n, gfx10.json; FLAT_SHADE [10]).
 *
 * The scan walks the program instruction by instruction (a literal or a second dword that looks
 * like a VINTRP is never rewritten) to its end, the first s_endpgm (or _saved, _ordered_ps_done)
 * no forward branch before it jumps past, as agc_dump.c finds it. An encoding it does not know
 * stops with the program's address and the word. The program's length has no bound of Ariel's own
 * (64 KiB until 2026-12-28, the dumper's; title D's play stopped on it): the scan ends at the
 * program's end or where GPU-visible memory ends. EMPTY_RUN zero dwords in a row that no forward
 * branch passes over are memory with no program in it (on gfx10 a zero dword is no instruction:
 * llvm-mc -mcpu=gfx1013 -disassemble gives v_illegal; VOP2 has no opcode 0): the code was not there
 * when the walk read it, and the scan stops by that name; the stop then looks for up to 1 s whether
 * the code arrives (the walk too early), and says it. Fewer zeros pass, as they did before. Other
 * code or data left there that decodes to an s_endpgm is not told from the program.
 * A scan that fails leaves the program's bytes in /tmp/ariel-flat-slot-<pid>-<va>.bin, 4 KiB past the
 * place it failed at, 1 MiB at most, and the words at that place in the log.
 * AGC_FLAT_SCAN_MUTATION (test builds): 1 (test_agc_submit_m67) the 64 KiB bound back, 2 (m68) empty memory not seen, 3 (m69) the failed program not kept.
 *
 * ARIEL_FLAT_SLOT=0 turns the rewrite off: a test control only (the 0-pixel frame of title H).
 *
 * The 3A stop's record (a diagnosis, no behaviour of its own: the run stops where it stopped
 * before). Each program keeps every P10 / P20 read it has (dword, the slot the title wrote,
 * attribute, channel, whether it was rewritten) and the SPI_PS_INPUT_CNTL_0..31 of its first draw.
 * At the stop, before it, the log gets: the packet that set SPI_SHADER_PGM_LO_PS; for each input
 * the program reads with P10 / P20, its SPI_PS_INPUT_CNTL now and at the first draw, decoded; the
 * reads; the program's s_getpc_b64 / s_setpc_b64 / s_swappc_b64 (a copy elsewhere would have to
 * relocate them); and the file /tmp/ariel-flat-slot-<pid>-<va>.bin (0600): the
 * program as the title wrote it, the rewritten reads put back on their slots.
 * AGC_FLAT_ORIG_MUTATION=1 (test_agc_submit_m21): the original slot is not kept (the rewritten
 * one recorded), the test's control. AGC_FLAT_PASS_MUTATION=1 (test_agc_submit_m24): FLAT_SHADE
 * alone counts as flat, a passthrough input with it (the rule before amendment 1), the control of
 * the passthrough checks. AGC_FLAT_DEFAULT_MUTATION=1 (test_agc_submit_m25): every default input
 * at a rewritten read stops (the rule before 6A as approved), the control of the default checks.
 */
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "agc_private.h"
#include "mem_peek.h"

#ifndef AGC_FLAT_ORIG_MUTATION
#define AGC_FLAT_ORIG_MUTATION 0
#endif
#ifndef AGC_FLAT_PASS_MUTATION
#define AGC_FLAT_PASS_MUTATION 0
#endif
#ifndef AGC_FLAT_DEFAULT_MUTATION
#define AGC_FLAT_DEFAULT_MUTATION 0
#endif
#ifndef AGC_FLAT_SCAN_MUTATION
#define AGC_FLAT_SCAN_MUTATION 0
#endif

#define FLAT_SHADE      (1u << 10)      /* SPI_PS_INPUT_CNTL_n FLAT_SHADE (gfx10.json; sdk draw.h) */
/* OFFSET's bit 5 (OFFSET [5:0], gfx10.json): with FLAT_SHADE a passthrough input, without it a
 * default value (Mesa 26.2.6 radv_cmd_buffer.c offset_to_ps_input; on gfx1013 passthrough reads give
 * the raw vertices, docs/BOARD-FACTS/hardware-memory-raster.md, uv-slots-pass) */
#define OFFSET_PASS     (1u << 5)
#define FP16_INTERP     (1u << 19)      /* SPI_PS_INPUT_CNTL_n FP16_INTERP_MODE (gfx10.json) */

/* a default input (OFFSET_PASS without FLAT_SHADE, no FP16_INTERP_MODE) whose constant is 0 on
 * channel `chan` (ATTRCHAN 0..3 = x..w). DEFAULT_VAL [9:8]: 0 (0,0,0,0), 1 (0,0,0,1), 2 (1,1,1,0),
 * 3 (1,1,1,1) (Mesa src/amd/common/nir/ac_nir.h AC_EXP_PARAM_DEFAULT_VAL_0000..1111). */
static bool default_zero(uint32_t cntl, unsigned chan)
{
	if ((cntl & (FLAT_SHADE | OFFSET_PASS)) != OFFSET_PASS || (cntl & FP16_INTERP))
		return false;
	unsigned dv = cntl >> 8 & 3u;
	return dv == 0 || (dv == 1 && chan < 3) || (dv == 2 && chan == 3);
}

/* true flat (amendment 1, 5A): FLAT_SHADE set, OFFSET_PASS clear; the control counts FLAT_SHADE alone.
 * With FP16_INTERP_MODE, OFFSET's bit 5 means "the low (or high) half not produced", not passthrough
 * (agc_shader.c interp_value writes 0x80420 | OFFSET | FLAT_SHADE for a matched flat fp16 input), so
 * such an input keeps the approved 1A rule: FLAT_SHADE alone makes it flat. */
static bool true_flat(uint32_t cntl)
{
#if AGC_FLAT_PASS_MUTATION == 1
	return cntl & FLAT_SHADE;
#else
	if (cntl & FP16_INTERP)
		return cntl & FLAT_SHADE;
	return (cntl & (FLAT_SHADE | OFFSET_PASS)) == FLAT_SHADE;
#endif
}
#define EMPTY_RUN       64u             /* zero dwords in a row that are no program: 256 bytes, the
					 * alignment of a program (SPI_SHADER_PGM_LO holds VA >> 8) */
#define KEEP_MAX        0x100000u       /* bytes of a program whose scan failed kept in its file */
#define HEAD            8u              /* first dwords kept to know the program again */

/*
 * The first dword's encoding: how many dwords the instruction has before its extensions (1 or 2),
 * 0 for one this scan does not know. gfx10, LLVM SIInstrFormats.td and the *Instructions.td
 * encodings, each form checked with llvm-mc -mcpu=gfx1013 -show-encoding (2026-11-15):
 *   [31:23] 0x17d SOP1, 0x17e SOPC, 0x17f SOPP; [31:28] 0xb SOPK; [31:30] 2 SOP2
 *   [31:25] 0x3f VOP1, 0x3e VOPC; [31] 0 VOP2
 *   [31:26] 0x32 VINTRP, 0x33 VOP3P, 0x35 VOP3, 0x36 DS, 0x37 FLAT / GLOBAL / SCRATCH,
 *           0x38 MUBUF, 0x3a MTBUF, 0x3c MIMG, 0x3d SMEM, 0x3e EXP
 */
static unsigned base_dwords(uint32_t w)
{
	if (w >> 23 == 0x17du || w >> 23 == 0x17eu || w >> 23 == 0x17fu)
		return 1;
	if (w >> 28 == 0xbu || w >> 30 == 2u)
		return 1;
	if (w >> 25 == 0x3fu || w >> 25 == 0x3eu || !(w >> 31))
		return 1;
	switch (w >> 26) {
	case 0x32u:
		return 1;
	case 0x33u: case 0x35u: case 0x36u: case 0x37u: case 0x38u: case 0x3au: case 0x3cu: case 0x3du: case 0x3eu:
		return 2;
	}
	return 0;
}

/* a VOP1 / VOP2 / VOPC SRC0 that adds a dword: 255 a literal, 0xf9 SDWA, 0xfa DPP, 0xe9 / 0xea
 * DPP8 / DPP8 with FI (LLVM SIDefines.h; 0xf9, 0xfa, 0xe9 seen in llvm-mc's encodings) */
static unsigned src0_extra(uint32_t src0)
{
	return src0 == 0xffu || src0 == 0xf9u || src0 == 0xfau || src0 == 0xe9u || src0 == 0xeau;
}

/* the dwords past the base: a literal, an SDWA / DPP word, MIMG's NSA address dwords. w1 is read
 * only for a 2-dword base. */
static unsigned extra_dwords(uint32_t w, uint32_t w1)
{
	if (w >> 23 == 0x17du)                          /* SOP1: SSRC0 [7:0] */
		return (w & 0xffu) == 0xffu;
	if (w >> 23 == 0x17eu)                          /* SOPC: SSRC0 [7:0], SSRC1 [15:8] */
		return (w & 0xffu) == 0xffu || (w >> 8 & 0xffu) == 0xffu;
	if (w >> 23 == 0x17fu)                          /* SOPP */
		return 0;
	if (w >> 28 == 0xbu)                            /* SOPK: s_setreg_imm32_b32 (op 0x15) has a literal */
		return (w >> 23 & 0x1fu) == 0x15u;
	if (w >> 30 == 2u)                              /* SOP2: SSRC0 [7:0], SSRC1 [15:8] */
		return (w & 0xffu) == 0xffu || (w >> 8 & 0xffu) == 0xffu;
	if (w >> 25 == 0x3fu || w >> 25 == 0x3eu)       /* VOP1, VOPC: SRC0 [8:0] */
		return src0_extra(w & 0x1ffu);
	if (!(w >> 31)) {                               /* VOP2: OP [30:25]; the madmk / madak / fmamk / fmaak
							 * forms (0x20 0x21 0x2c 0x2d 0x37 0x38) carry K */
		unsigned op = w >> 25 & 0x3fu;
		bool k = op == 0x20u || op == 0x21u || op == 0x2cu || op == 0x2du || op == 0x37u || op == 0x38u;
		uint32_t src0 = w & 0x1ffu;
		return (k || src0 == 0xffu) + (src0 == 0xf9u || src0 == 0xfau || src0 == 0xe9u || src0 == 0xeau);
	}
	switch (w >> 26) {
	case 0x33u: case 0x35u:                         /* VOP3P, VOP3: SRC0..2 in w1 [8:0] [17:9] [26:18] */
		return (w1 & 0x1ffu) == 0xffu || (w1 >> 9 & 0x1ffu) == 0xffu || (w1 >> 18 & 0x1ffu) == 0xffu;
	case 0x3cu:                                     /* MIMG: NSA [2:1], address dwords past the 2 */
		return w >> 1 & 3u;
	}
	return 0;
}

unsigned ariel_gfx10_insn_dwords(const uint32_t *w)
{
	unsigned base = base_dwords(w[0]);
	return base ? base + extra_dwords(w[0], base == 2 ? w[1] : 0) : 0;
}

/* SOPP ([31:23] 0x17f) opcodes [22:16]: the ends and the branches with a SIMM16 dword offset from
 * the next instruction (LLVM SOPInstructions.td; llvm-mc: s_endpgm 0xbf810000, _saved 0xbf9b0000,
 * _ordered_ps_done 0xbf9e0000, s_branch 0x02, s_cbranch_* 0x04-0x09, s_cbranch_cdbg* 0x17-0x1a) */
static bool sopp_end(unsigned op) { return op == 0x01u || op == 0x1bu || op == 0x1eu; }
static bool sopp_branch(unsigned op) { return op == 0x02u || (op >= 0x04u && op <= 0x09u) || (op >= 0x17u && op <= 0x1au); }

/* one v_interp_mov of P10 / P20: its dword in the program, the slot (VSRC 0 P10, 1 P20) the title
 * wrote, ATTR, ATTRCHAN; rewritten to P0 or not */
struct fs_read {
	uint32_t dw;
	uint8_t slot, attr, chan;
	bool rewritten;
};

struct prog {
	uint64_t va;
	uint32_t head[HEAD];
	bool scanned;           /* reads is known (a program first drawn with no flat input is not scanned) */
	uint32_t reads;         /* attributes read by a v_interp_mov of P10 / P20 */
	uint32_t flat;          /* which of them were flat at its first scan (rewritten unless off) */
	unsigned nfix;          /* the reads rewritten */
	unsigned nrd;
	struct fs_read *rd;     /* every v_interp_mov of P10 / P20, in program order */
	uint32_t bytes;
	uint32_t cntl0[32], written0;   /* SPI_PS_INPUT_CNTL_0..31 at its first draw, which were written */
	unsigned pc[3];         /* s_getpc_b64, s_setpc_b64, s_swappc_b64 in the program */
	uint32_t pc_at[3];      /* the first of each, byte offset */
};

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static struct prog *g_prog;
static unsigned g_nprog, g_cap;
static bool g_off_said;

/*
 * The table's index by address (known() runs at every draw that sets a pixel shader, under g_lock):
 * open addressing with linear probing, g_slot holding g_prog's index + 1 (0: empty), at least
 * twice g_cap. The scan it replaces grew with the table: an offline walk of one of title F's
 * play buffers (34,516 dwords, 707 draws) took 0.52 ms with an empty table and 2.76 ms with 3,000
 * programs, 0.34 ms with this index at either size (2026-12-11, an i7-7700K, not the board); on
 * the board the submit's walk took 3.7 ms a buffer in play (TODO/part3-title-f.md). An address is
 * in g_prog at most once (known() forgets an entry before a new one for its address is added), so
 * the index finds the entry the scan found. Rebuilt whole when the table grows or forgets an entry
 * (how often a title forgets one is not measured; a rebuild costs O(g_cap), still less than the
 * scan it replaces did at every draw).
 */
static uint32_t *g_slot;
static unsigned g_nslot;                /* a power of two, or 0 before the first program */

static unsigned slot_of(uint64_t va)
{
	uint64_t h = va * 0x9e3779b97f4a7c15ull;      /* Fibonacci hashing: 2^64 / the golden ratio */
	return (unsigned)(h >> 32) & (g_nslot - 1u);
}

static void index_put(unsigned k)
{
	unsigned s = slot_of(g_prog[k].va);
	while (g_slot[s])
		s = (s + 1u) & (g_nslot - 1u);
	g_slot[s] = k + 1u;
}

/* the index for g_cap entries, from g_prog[0, g_nprog); false when out of memory (no index then:
 * known() scans) */
static bool index_build(void)
{
	unsigned n = 16;
	while (n < 2u * g_cap)
		n *= 2u;
	if (n != g_nslot) {
		uint32_t *s = realloc(g_slot, n * sizeof *s);
		if (!s) {
			free(g_slot);
			g_slot = NULL, g_nslot = 0;
			return false;
		}
		g_slot = s, g_nslot = n;
	}
	memset(g_slot, 0, g_nslot * sizeof *g_slot);
	for (unsigned k = 0; k < g_nprog; k++)
		index_put(k);
	return true;
}

/* the entry kept for va, or NULL */
static struct prog *find(uint64_t va)
{
	if (!g_nslot) {
		for (unsigned k = 0; k < g_nprog; k++)
			if (g_prog[k].va == va)
				return &g_prog[k];
		return NULL;
	}
	for (unsigned s = slot_of(va); g_slot[s]; s = (s + 1u) & (g_nslot - 1u))
		if (g_prog[g_slot[s] - 1u].va == va)
			return &g_prog[g_slot[s] - 1u];
	return NULL;
}

/* ARIEL_FLAT_SLOT=0, read at each call (a test turns it on in a child) */
static bool rewrite_off(void)
{
	const char *s = getenv("ARIEL_FLAT_SLOT");
	if (!s || strcmp(s, "0"))
		return false;
	if (!__atomic_exchange_n(&g_off_said, true, __ATOMIC_RELAXED))
		printf("[agcdriver] flat slot: ARIEL_FLAT_SLOT=0, the P10 / P20 reads of flat inputs are left as the "
		       "title wrote them (a test control, not the console's way)\n");
	return true;
}

/* the GPU-visible check, once per 4 KiB page the scan enters: a page is kept only when all of it is
 * visible, so a visible range that ends inside a page is checked word by word there (the title's
 * mappings are whole 16 KiB pages, kernel_direct.c; the test's arena may end anywhere) */
static bool visible(uint64_t va, uint64_t *page)
{
	uint64_t p = va & ~0xfffull;
	if (p == *page)
		return true;
	if (ariel_gpu_range(p, 0x1000))
		*page = p;
	else if (!ariel_gpu_range(va, 4))
		return false;
	return true;
}

/*
 * Scans the program at va to its end: e->reads, e->bytes; with `write`, the reads of attributes
 * in `flat` are rewritten to P0 and recorded in e->rd. 0, or -1 with the reason in why, *at the
 * offset it stopped at and *empty the offset of the zeros when that is the reason (else NOT_EMPTY).
 */
#define NOT_EMPTY       UINT64_MAX
static int scan(uint64_t va, uint32_t flat, bool write, struct prog *e, uint64_t *at, uint64_t *empty, char *why,
		size_t n)
{
	uint64_t page = 1, off = 0, reach = 0;  /* page 1: no page checked yet */
	unsigned zeros = 0;
	*empty = NOT_EMPTY;
	e->reads = 0;
	e->nrd = e->nfix = 0;
	memset(e->pc, 0, sizeof e->pc);
	for (;;) {
		*at = off;
		if (AGC_FLAT_SCAN_MUTATION == 1 && off >= 0x10000u) {
			snprintf(why, n, "the pixel shader at %#" PRIx64 ": no end within 65536 bytes", va);
			return -1;
		}
		if (off > UINT32_MAX - 64u) {   /* prog.bytes and fs_read.dw are 32-bit */
			snprintf(why, n, "the pixel shader at %#" PRIx64 ": no end within 4 GiB", va);
			return -1;
		}
		if (!visible(va + off, &page)) {
			snprintf(why, n, "the pixel shader at %#" PRIx64 " runs past GPU-visible memory at +%#" PRIx64
				 " before its end", va, off);
			return -1;
		}
		uint32_t *w = (uint32_t *)(uintptr_t)(va + off);
		zeros = w[0] || off < reach ? 0 : zeros + 1u;   /* behind a branch: data it may jump over */
		if (zeros == EMPTY_RUN && AGC_FLAT_SCAN_MUTATION != 2) {
			*empty = off - (EMPTY_RUN - 1u) * 4u;
			snprintf(why, n, "the pixel shader at %#" PRIx64 ": no code from +%#" PRIx64 " on, %u zero dwords in "
				 "a row", va, *empty, EMPTY_RUN);
			return -1;
		}
		unsigned base = base_dwords(w[0]);
		if (!base) {
			snprintf(why, n, "the pixel shader at %#" PRIx64 ": an encoding the flat-slot scan does not know "
				 "at +%#" PRIx64 " (%#x)", va, off, w[0]);
			return -1;
		}
		unsigned len = base;
		if (base == 2u && !visible(va + off + 4u, &page))
			len = 0;
		else
			len += extra_dwords(w[0], base == 2u ? w[1] : 0);
		if (!len || !visible(va + off + len * 4u - 4u, &page)) {
			snprintf(why, n, "the pixel shader at %#" PRIx64 " runs past GPU-visible memory at +%#" PRIx64,
				 va, off);
			return -1;
		}
		uint32_t x = w[0];
		off += len * 4u;
		if (x >> 23 == 0x17fu) {
			unsigned op = x >> 16 & 0x7fu;
			if (sopp_end(op) && off > reach) {
				e->bytes = (uint32_t)off;
				return 0;
			}
			if (sopp_branch(op)) {
				int64_t t = (int64_t)off + (int64_t)(int16_t)(x & 0xffffu) * 4;
				if (t > (int64_t)reach)
					reach = (uint64_t)t;
			}
			continue;
		}
		/* SOP1 ([31:23] 0x17d) OP [15:8]: s_getpc_b64 0x1f, s_setpc_b64 0x20, s_swappc_b64 0x21
		 * (LLVM SOPInstructions.td, gfx10; llvm-mc -mcpu=gfx1013: s_getpc_b64 s[4:5] 0xbe841f00,
		 * s_setpc_b64 s[4:5] 0xbe802004, s_swappc_b64 s[2:3], s[4:5] 0xbe822104) */
		if (x >> 23 == 0x17du && (x >> 8 & 0xffu) >= 0x1fu && (x >> 8 & 0xffu) <= 0x21u) {
			unsigned k = (x >> 8 & 0xffu) - 0x1fu;
			if (!e->pc[k]++)
				e->pc_at[k] = (uint32_t)(off - len * 4u);
			continue;
		}
		if (x >> 26 != 0x32u || (x >> 16 & 3u) != 2u || (x & 0xffu) > 1u)
			continue;               /* not a v_interp_mov of P10 / P20 */
		unsigned attr = x >> 10 & 0x3fu;
		if (attr >= 32u) {
			snprintf(why, n, "the pixel shader at %#" PRIx64 ": v_interp_mov of attribute %u at +%#" PRIx64
				 " (SPI_PS_INPUT_CNTL has 32)", va, attr, off - 4u);
			return -1;
		}
		e->reads |= 1u << attr;
		struct fs_read *grown = realloc(e->rd, (e->nrd + 1u) * sizeof *e->rd);
		if (!grown) {
			snprintf(why, n, "the flat-slot table: out of memory");
			return -1;
		}
		e->rd = grown;
		bool fix = write && (flat >> attr & 1u);
		e->rd[e->nrd++] = (struct fs_read){ (uint32_t)(off / 4u - 1u),
#if AGC_FLAT_ORIG_MUTATION == 1
						    fix ? 2u : (uint8_t)(x & 0xffu),       /* the control */
#else
						    (uint8_t)(x & 0xffu),
#endif
						    (uint8_t)attr, (uint8_t)(x >> 8 & 3u), fix };
		if (!fix)
			continue;
		e->nfix++;
		w[0] = (x & ~0xffu) | 2u;       /* VSRC 2 = P0 */
	}
}

/* the entry of the program at va, if it is the one kept: the same first dwords, and every word
 * rewritten still on P0. The caller has checked the first 256 bytes only: a shorter program may be
 * there now, so a word further on is read only in GPU-visible memory */
static struct prog *known(uint64_t va)
{
	struct prog *e = find(va);
	if (!e)
		return NULL;
	const uint32_t *w = (const uint32_t *)(uintptr_t)va;
	bool same = !memcmp(w, e->head, sizeof e->head);
	uint64_t page = 1;      /* no page checked yet */
	for (unsigned f = 0; same && f < e->nrd; f++) {
		const uint64_t off = (uint64_t)e->rd[f].dw * 4u;
		same = !e->rd[f].rewritten ||
		       ((off < 256u || visible(va + off, &page)) && (w[e->rd[f].dw] & 0xffu) == 2u);
	}
	if (same)
		return e;
	free(e->rd);            /* other code there now: forgotten, scanned again */
	*e = g_prog[--g_nprog];
	index_build();
	return NULL;
}

static void names(char *s, size_t n, uint32_t mask)
{
	int len = 0;
	s[0] = 0;
	for (unsigned a = 0; a < 32 && len < (int)n - 4; a++)
		if (mask >> a & 1u)
			len += snprintf(s + len, n - len, "%s%u", len ? " " : "", a);
}


/*
 * One SPI_PS_INPUT_CNTL_n, decoded (Mesa src/amd/registers/gfx10.json SPI_PS_INPUT_CNTL_0: OFFSET
 * [5:0], DEFAULT_VAL [9:8], FLAT_SHADE [10]). The kind by FLAT_SHADE and OFFSET's bit 5 (0x20):
 * 0 smooth, 0x400 flat, 0x20 a default value (Mesa radv_cmd_buffer.c offset_to_ps_input: OFFSET
 * 0x20 | DEFAULT_VAL; DEFAULT_VAL 0..3 = (0,0,0,0) (0,0,0,1) (1,1,1,0) (1,1,1,1), src/amd/common/nir/ac_nir.h
 * AC_EXP_PARAM_DEFAULT_VAL_0000..1111), 0x420 passthrough (the same function, "explicit": OFFSET
 * | 0x20 with FLAT_SHADE, "force parameter cache to be read in passthrough mode").
 */
static void cntl_text(char *s, size_t n, uint32_t v, bool written)
{
	static const char *const dv[4] = { "(0,0,0,0)", "(0,0,0,1)", "(1,1,1,0)", "(1,1,1,1)" };
	uint32_t kind = v & 0x420u;
	char k[48];
	if (kind == 0x20u)
		snprintf(k, sizeof k, "default %s", dv[v >> 8 & 3u]);
	else
		snprintf(k, sizeof k, "%s", kind == 0x420u ? "passthrough (0x420)" : kind ? "flat" : "smooth");
	snprintf(s, n, "%#x (OFFSET %#x%s, DEFAULT_VAL %u, FLAT_SHADE %u%s: %s%s)", v, v & 0x3fu,
		 v & 0x20u ? " with the 0x20 bit" : "", v >> 8 & 3u, v >> 10 & 1u,
		 v & FP16_INTERP ? ", FP16_INTERP_MODE 1" : "", k, written ? "" : "; not written, CLEAR_STATE's");
}

/* the `bytes` of the program at va into a new file, its name in path, each rewritten read back on the
 * slot the title wrote; 0 or an errno value, with no partial file left */
static int keep_program(const struct prog *e, uint64_t va, uint32_t bytes, char *path, size_t n)
{
	snprintf(path, n, "/tmp/ariel-flat-slot-%d-%" PRIx64 ".bin", (int)getpid(), va);
	uint32_t *copy = malloc(bytes ? bytes : 4u);
	int err = 0;
	if (!copy)
		err = ENOMEM;
	else if (!ariel_gpu_range(va, bytes) || !ariel_mem_read(va, copy, bytes)) {
		err = EFAULT; /* the program's memory is no longer the title's GPU-visible memory, or unmapped */
		free(copy);
	} else {
		for (unsigned k = 0; k < e->nrd; k++)
			if (e->rd[k].rewritten && e->rd[k].dw < bytes / 4u)
				copy[e->rd[k].dw] = (copy[e->rd[k].dw] & ~0xffu) | e->rd[k].slot;
		/* a new file of our own: a file left in /tmp is removed first, O_EXCL refuses a race */
		unlink(path);
		int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
		if (fd < 0)
			err = errno;
		else {
			const char *b = (const char *)copy;
			size_t left = bytes;
			while (left && !err) {
				errno = 0;
				ssize_t w = write(fd, b, left);
				if (w > 0) {
					b += w;
					left -= (size_t)w;
				} else if (w < 0 && errno == EINTR)
					continue;
				else
					err = errno ? errno : EIO;
			}
			if (close(fd) && !err)
				err = errno ? errno : EIO;
			if (err)
				unlink(path); /* no partial file next to a "not written" line */
		}
		free(copy);
	}
	return err;
}

/* a failed scan, kept past g_lock for its record */
struct scan_fail {
	struct prog e;          /* its rd is owned here */
	uint64_t at, empty;     /* scan()'s */
	bool failed;
};

/*
 * A failed scan's record, into the log before the stop: the words where it failed, the program's bytes in a
 * file (with the scan's rewrites taken back) and, for a program that was not there, whether its code
 * arrives within 1 s: then the walk read it too early. Code that a packet of this same buffer would
 * write does not arrive: the buffer is not on the GPU yet. A diagnosis: the run stops either way.
 * Called without g_lock (another thread's draw, or a handler raised here, may need it meanwhile). The
 * title may unmap the program at any time: every read is mem_peek.h's, which cannot fault.
 * Its limits: "gone" is also said when /proc/self/mem cannot be opened; zeros under a forward branch
 * are named from the branch's target on; and two threads that fail on one program at once write one
 * file, the second's perhaps with reads the first had already moved to P0.
 */
static void report_scan(const struct scan_fail *f)
{
	const char *p = "[agcdriver] flat slot scan:";
	const uint64_t va = f->e.va, code = va + f->empty;
	if (f->empty != NOT_EMPTY) {
		struct timespec t0, t;
		uint64_t v = 0;
		unsigned ms = 0;
		bool mapped;
		clock_gettime(CLOCK_MONOTONIC, &t0);
		while ((mapped = ariel_gpu_range(code, 4) && ariel_mem_peek(code, 4, &v)) && !v && ms < 1000u) {
			nanosleep(&(struct timespec){ .tv_nsec = 10000000 }, NULL);
			clock_gettime(CLOCK_MONOTONIC, &t);
			ms = (unsigned)((t.tv_sec - t0.tv_sec) * 1000 + (t.tv_nsec - t0.tv_nsec) / 1000000);
		}
		if (!mapped)
			printf("%s the memory at %#" PRIx64 " was gone %u ms after the walk read it as zeros\n", p, code, ms);
		else if (v)
			printf("%s the code at %#" PRIx64 " arrived about %u ms after the walk read it as zeros: read too "
			       "early\n", p, code, ms);
		else
			printf("%s the code at %#" PRIx64 " still zero %u ms after the walk read it\n", p, code, ms);
	}
	uint32_t w[8];
	uint64_t first = f->at >= 16u ? f->at - 16u : 0;
	if (ariel_gpu_range(va + first, sizeof w) && ariel_mem_read(va + first, w, sizeof w))
		printf("%s the words at +%#" PRIx64 ": %08x %08x %08x %08x %08x %08x %08x %08x\n", p, first, w[0], w[1], w[2],
		       w[3], w[4], w[5], w[6], w[7]);
	uint32_t bytes = 0, want = f->at + 4096u > KEEP_MAX ? KEEP_MAX : (uint32_t)f->at + 4096u;
	while (bytes < want && ariel_gpu_range(va + bytes, 256))
		bytes += 256u;
	char path[96];
	int err = AGC_FLAT_SCAN_MUTATION == 3 ? ENOTSUP : bytes ? keep_program(&f->e, va, bytes, path, sizeof path) : EFAULT;
	if (err)
		printf("%s the program at %#" PRIx64 " not kept (%s)\n", p, va, strerror(err));
	else
		printf("%s stopped at +%#" PRIx64 "; the program's first %u bytes, as the title wrote them: %s\n", p, f->at,
		       bytes, path);
	fflush(stdout);
}

/* the 3A stop's record, into the log before the stop (see the top of this file) */
static void report_3a(const struct prog *e, uint64_t va, const struct agc_flat_draw *d)
{
	static const char ch[4] = { 'x', 'y', 'z', 'w' };
	static const char *const pc[3] = { "s_getpc_b64", "s_setpc_b64", "s_swappc_b64" };
	const char *p = "[agcdriver] flat slot 3A:";
	char where[48] = "";
	if (d->lo_where)
		snprintf(where, sizeof where, " of the jump target %#" PRIx64, d->lo_where);
	if (!d->lo_by)
		printf("%s the pixel shader at %#" PRIx64 " (%u bytes), SPI_SHADER_PGM_LO_PS set by a packet the walk "
		       "did not record\n", p, va, e->bytes);
	else if (d->lo_array)
		printf("%s the pixel shader at %#" PRIx64 " (%u bytes), SPI_SHADER_PGM_LO_PS set by %s at dword %u%s "
		       "(%#x), its pair at %#" PRIx64 "\n", p, va, e->bytes, d->lo_by, d->lo_at, where, d->lo_head,
		       d->lo_array);
	else
		printf("%s the pixel shader at %#" PRIx64 " (%u bytes), SPI_SHADER_PGM_LO_PS set by %s at dword %u%s "
		       "(%#x)\n", p, va, e->bytes, d->lo_by, d->lo_at, where, d->lo_head);
	for (unsigned a = 0; a < 32; a++) {
		if (!(e->reads >> a & 1u))
			continue;
		char now[192], first[192];
		bool w = d->written >> a & 1u;
		cntl_text(now, sizeof now, w ? d->cntl[a] : 0, w);
		cntl_text(first, sizeof first, e->cntl0[a], e->written0 >> a & 1u);
		printf("%s SPI_PS_INPUT_CNTL_%u now %s; at the first draw %s\n", p, a, now, first);
	}
	for (unsigned k = 0; k < e->nrd; k++) {
		const struct fs_read *r = &e->rd[k];
		printf("%s read at +%#x: v_interp_mov %s attr%u.%c%s\n", p, r->dw * 4u,
		       r->slot == 0 ? "P10" : r->slot == 1 ? "P20" : "P0", r->attr, ch[r->chan & 3u],
		       r->rewritten ? ", rewritten to P0" : ", as the title wrote it");
	}
	char pcs[160];
	int len = 0;
	for (unsigned k = 0; k < 3; k++)
		len += e->pc[k] ? snprintf(pcs + len, sizeof pcs - len, "%s%s %u (first at +%#x)", k ? ", " : "", pc[k],
					   e->pc[k], e->pc_at[k])
				: snprintf(pcs + len, sizeof pcs - len, "%s%s 0", k ? ", " : "", pc[k]);
	printf("%s %s\n", p, pcs);

	/* the program as the title wrote it: the bytes now, each rewritten read on its kept slot */
	char path[96];
	int err = keep_program(e, va, e->bytes, path, sizeof path);
	if (err)
		printf("%s the program as the title wrote it: %s not written (%s)\n", p, path, strerror(err));
	else
		printf("%s the program as the title wrote it (%u bytes, %u rewritten read(s) put back): %s\n", p, e->bytes,
		       e->nfix, path);
	fflush(stdout);
}

int ariel_agc_flat_slot(uint64_t va, const struct agc_flat_draw *d, char *why, size_t n)
{
	if (rewrite_off())
		return 0;
	uint32_t flat = 0;
	for (unsigned a = 0; a < 32; a++)
		if ((d->written >> a & 1u) && true_flat(d->cntl[a]))
			flat |= 1u << a;
	struct scan_fail f = { .empty = NOT_EMPTY };
	pthread_mutex_lock(&g_lock);
	int r = 0;
	struct prog *e = known(va);
	if (e) {
		if (flat && !e->scanned) {      /* first drawn with no flat input: read now, nothing rewritten */
			if (scan(va, 0, false, e, &f.at, &f.empty, why, n)) {
				f.e = *e;               /* the entry forgotten: its reads are f's now */
				*e = g_prog[--g_nprog];
				index_build();
				f.failed = true;
				r = -1;
				goto out;
			}
			e->scanned = true;
		}
		uint32_t moved = (flat ^ e->flat) & e->reads, fp16 = 0;
		/* only at a draw whose kind changed: a rewritten attribute now a default input passes when
		 * each rewritten read of it is on a channel whose constant is 0; one with FP16_INTERP_MODE
		 * is named, never classified */
		if (moved) {
			uint32_t keep = moved & e->flat;
			for (unsigned k = 0; k < e->nrd; k++) {
				const struct fs_read *rd = &e->rd[k];
				if (!rd->rewritten || !(moved >> rd->attr & 1u))
					continue;
				uint32_t c = d->written >> rd->attr & 1u ? d->cntl[rd->attr] : 0;
				if (c & FP16_INTERP)
					fp16 |= 1u << rd->attr;
				if (AGC_FLAT_DEFAULT_MUTATION || !default_zero(c, rd->chan))
					keep &= ~(1u << rd->attr);
			}
			moved &= ~(keep & ~fp16);
		}
		if (moved) {
			char at[160], at16[160];
			report_3a(e, va, d);
			names(at, sizeof at, moved);
			names(at16, sizeof at16, fp16);
			snprintf(why, n, "flat slot: the pixel shader at %#" PRIx64 " reads attribute(s) %s with "
				 "v_interp_mov P10 / P20, %s at its first draw and %s now%s%s%s (sdk/PROPOSAL-flat-slot.md 3A)",
				 va, at, e->flat & moved ? "flat" : "not flat", e->flat & moved ? "not flat" : "flat",
				 fp16 ? "; attribute(s) " : "", fp16 ? at16 : "",
				 fp16 ? " now with FP16_INTERP_MODE (fp16, not classified; sdk/PROPOSAL-flat-slot-amendment1.md)" : "");
			r = -1;
		}
		goto out;
	}
	if (g_nprog == g_cap) {
		unsigned cap = g_cap ? g_cap * 2u : 64u;
		struct prog *grown = realloc(g_prog, cap * sizeof *g_prog);
		if (!grown) {
			snprintf(why, n, "the flat-slot table: out of memory");
			r = -1;
			goto out;
		}
		g_prog = grown, g_cap = cap;
		index_build();
	}
	e = &g_prog[g_nprog];
	memset(e, 0, sizeof *e);
	e->va = va;
	e->written0 = d->written;
	for (unsigned a = 0; a < 32; a++)
		e->cntl0[a] = d->written >> a & 1u ? d->cntl[a] : 0;
	if (flat) {
		if (scan(va, flat, true, e, &f.at, &f.empty, why, n)) {
			f.e = *e;
			f.failed = true;
			r = -1;
			goto out;
		}
		e->scanned = true;
		e->flat = flat & e->reads;
	}
	memcpy(e->head, (const void *)(uintptr_t)va, sizeof e->head);
	g_nprog++;
	if (g_nslot)
		index_put(g_nprog - 1u);
	if (e->nfix) {
		char at[160];
		names(at, sizeof at, e->flat);
		printf("[agcdriver] flat slot: the pixel shader at %#" PRIx64 " (%u bytes): %u v_interp_mov P10 / P20 "
		       "-> P0 on flat attribute(s) %s (sdk/PROPOSAL-flat-slot.md)\n", va, e->bytes, e->nfix, at);
	}
	r = (int)e->nfix;
out:
	pthread_mutex_unlock(&g_lock);
	if (f.failed) {
		report_scan(&f);
		free(f.e.rd);
	}
	return r;
}
