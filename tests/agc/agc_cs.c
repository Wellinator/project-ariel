// SPDX-License-Identifier: MIT
/*
 * Project Ariel - Part II, step B: a compute shader extracted from a PS5 title, run through the SDK.
 *
 *   agc_cs --hdr FILE.hdr --code FILE.code [--no-dispatch]
 *          [--copy N] | [--fill N --value V --rel-at O --count-at O [--count C]] | [--scan N --vsharp-at O]
 *
 * FILE.hdr is the shader's AGC header block and FILE.code its program, as
 * `tools/ps5scan/ps5scan.py shaders --extract` writes them under private/ (never versioned;
 * nothing of a title is in this program). The header's SH register list is what an AGC title
 * hands the driver (AnyPS5 6c1efc7 core/libs/SceShaders.hpp, struct Shader; level 3): this
 * program derives the SDK's shader description from it, checks that the SDK computes the same
 * COMPUTE_PGM_RSRC1/2/3, and then dispatches with the header's values as they are (the PS5 way:
 * the driver writes the title's registers and only fills in the code address).
 *
 * --copy N: the workload for a shader with the copy signature (user SGPRs s[0:3] the destination
 * V#, s[4:7] the source V#, 64 threads per workgroup, element = workgroup * 64 + thread): N
 * dwords from a CPU-written pattern, N / 64 workgroups. The destination is poisoned first and a
 * guard after it must stay intact. The V#s are the SDK's strided buffer descriptor (stride 4,
 * NUM_RECORDS = N, OOB_SELECT structured: ariel_desc_vertex_buffer, whose sources are in
 * sdk/include/ariel/desc.h).
 * --fill N: a shader that reads its resource table from memory (user SGPRs s[0:1] = the table's
 * address): at --rel-at a 64-bit offset from the table to the buffer, at --count-at a 32-bit
 * count C (default N). Expected: the first C dwords = V, the rest untouched (poisoned).
 * --scan N: the table holds the buffer's V# at --vsharp-at; the buffer, a CPU-written pattern, is
 * expected to become its exclusive prefix sum per workgroup (in place).
 * The table offsets come from reading the shader's code (tests/agc/README.md).
 * --no-dispatch: the control: the same frame without the dispatch must be judged wrong in exactly
 * the dwords the shader has to change.
 * --console-dispatch (Part III, libSceAgc sceAgcCbDispatch): the DISPATCH_DIRECT packet as a
 * console's libSceAgc writes it (prosper 3ea5cb9 agcbuild_CbDispatch_a-c, research/libSceAgc-spec/packet-writers.md):
 * header 0xc0031500, without the SHADER_TYPE bit (bit 1) that RADV and the SDK set on the gfx ring
 * (mesa radv_cmd_buffer.c PKT3_SHADER_TYPE_S(1)), and the initiator (modifier & 0xa038) | 0x41,
 * the modifier being the header's (specials + 0x10).
 * --marker-pop (libSceAgc sceAgcDcbPopMarker): before the dispatch, the three dwords a console's
 * sceAgcDcbPopMarker wrote (prosper agcbuild_DcbPopMarker_a-c): 0xc0017904 0x00000342 0xc2000000,
 * SET_UCONFIG_REG with RESET_FILTER_CAM (mesa sid.h PKT3_RESET_FILTER_CAM_S, bit 2) of
 * SQ_THREAD_TRACE_USERDATA_2 (0x30d08, gfx10.json), with no thread trace running.
 * --title-sync (libSceAgc sceAgcDcbEventWrite, sceAgcDcbAcquireMem): after the dispatch, title A's
 * sync as Ariel writes it (research/libSceAgc-spec.md): EVENT_WRITE PS_PARTIAL_FLUSH (0xc0004600
 * 0x410) and ACQUIRE_MEM with coher_cntl 0x7fc0 (CB0-7 and DB DEST_BASE_ENA, gfx10.json
 * CP_ME_COHER_CNTL: the surface-sync stall bits PAL's BuildAcquireMemInternal writes on GFX10;
 * mesa writes none on GFX10), the whole range (base 1, size 0xff_fffffffe in 256-byte units, the
 * console's own words for a whole range), poll 10, GCR 0x380 (GLK_INV | GLV_INV | GL1_INV).
 * --label-write (libSceAgc sceAgcDcbWriteData): after the dispatch, title A's label write as Ariel
 * writes it: WRITE_DATA (0x37) with ENGINE_SEL ME, DST_SEL 2 (TC_L2), WR_CONFIRM (PAL
 * PM4_PFP_WRITE_DATA; mesa writes DST_SEL 5 only) of one dword to a label in GTT, read back.
 * --label-control: the same packet with a NOP header: the label must keep its first value.
 * --odd-ib (libSceAgcDriver sceAgcDriverSubmitDcb, sdk/PROPOSAL-agc-runtime.md 2A: the title's
 * buffer at its own address as an IB): after the frame, one more amdgpu submission of two IBs: an
 * 8-dword NOP IB at a 256-byte boundary (the system's part), then a 7-dword IB at an address 16
 * bytes past a 32-byte boundary (title A's first buffer: 298 dwords at ..270), a NOP of 2 dwords
 * then the label write of --label-write as its last packet. Neither the start (32 bytes, the
 * kernel's ib_start_alignment; mesa allocates at 256) nor the size (mesa pads GFX IBs to 8 dwords,
 * ac_gpu_info.c ac_ip_type_dw_padding_minus_1) is what mesa gives the CP: the label proves that
 * the CP ran the IB to its last dword. --odd-ib-control: the label write as a NOP.
 *
 * --vsharp-word3 W (libSceAgcDriver sceAgcDriverSubmitDcb, title A's first buffer): the copy's two
 * V#s with W as their dword 3. Title A passes this shader its V#s inline with dword 3 0x00014204
 * (DST_SEL X 0 0 1, FORMAT 20, RESOURCE_LEVEL bit 24 = 0, OOB_SELECT 0; gfx10.json
 * SQ_BUF_RSRC_WORD3); mesa writes RESOURCE_LEVEL 1 on GFX10 (ac_gpu_info.c
 * has_desc_resource_level, ac_descriptors.c), as the SDK does.
 * --tmpring X: COMPUTE_TMPRING_SIZE (0xB860, gfx10.json) = X just before the dispatch (title A's
 * shader object carries 0x500: WAVES 0x500, WAVESIZE 0); the SDK writes 0.
 * --reset-queue (libSceAgc sceAgcDcbResetQueue): just before the DISPATCH_DIRECT, after the
 * dispatch's SH state, the 13 dwords Ariel writes for title A's call (0x3ff, 0), the frame of a
 * console's agcbuild_DcbResetQueue_b: a header-only NOP, a thread-trace tag, LOAD_CONTEXT_REG_INDEX
 * (0x9F) offset_and_data with address 0 and no pairs, the closing tag (research/libSceAgc-spec.md).
 * A CP that hung on the empty load would miss the fence; one that reset state would break the copy.
 *
 * Dispatch initiator: the SDK's (COMPUTE_SHADER_EN | ORDER_MODE, CS_W32_EN from the header's wave
 * size) with x = workgroups; the header's dispatch modifier (specials + 0x10) is printed, not
 * applied (open: see tests/agc/README.md).
 *
 * Exit: 0 ok, 1 setup / header refused, 2 fence timeout, 3 data wrong, 4 submission refused,
 * 5 guard changed.
 */
#include <errno.h>
#include <getopt.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/compute.h"
#include "ariel/desc.h"
#include "ariel/device.h"
#include "ariel/heap.h"
#include "ariel/ring.h"

#define TIMEOUT_NS  3000000000ull
#define GUARD_BYTES 4096u
#define POISON      0xDEADBEEFu
#define MARK        0xA5A5A5A5u
#define LABEL_INIT  0x5A5A5A5Au
#define LABEL_VALUE 0x600DF00Du

/* struct Shader (AnyPS5 SceShaders.hpp), x86-64 layout; pointer fields hold offsets relative to
 * the field itself in the extracted header (observed, tools/ps5scan/ps5scan.py) */
#define H_MAGIC         0x00
#define H_VERSION       0x04
#define H_SH_REGS       0x20
#define H_SPECIALS      0x28
#define H_HEADER_SIZE   0x40
#define H_TYPE          0x5a
#define H_NUM_SH        0x5c
#define AGC_MAGIC       0x34333231u     /* "1234", ShaderRegistry.cpp */
#define AGC_VERSION     0x18u

/* SH register offsets from 0x2C00 dwords (Mesa src/amd/registers/gfx10.json) */
#define SH_NUM_THREAD_X 0x207
#define SH_NUM_THREAD_Y 0x208
#define SH_NUM_THREAD_Z 0x209
#define SH_PGM_LO       0x20c
#define SH_PGM_HI       0x20d
#define SH_PGM_RSRC1    0x212
#define SH_PGM_RSRC2    0x213
#define SH_PGM_RSRC3    0x228
#define SH_CHKSUM       0x22a           /* COMPUTE_SHADER_CHKSUM: written twice per header, not used */
#define INIT_CS_W32_EN  (1u << 15)      /* COMPUTE_DISPATCH_INITIATOR, gfx10.json */

static void *slurp(const char *path, size_t *n)
{
	FILE *f = fopen(path, "rb");
	if (!f) {
		fprintf(stderr, "[error] %s: %s\n", path, strerror(errno));
		return NULL;
	}
	fseek(f, 0, SEEK_END);
	long sz = ftell(f);
	fseek(f, 0, SEEK_SET);
	void *p = malloc(sz > 0 ? (size_t)sz : 1);
	if (!p || fread(p, 1, (size_t)sz, f) != (size_t)sz) {
		fclose(f);
		free(p);
		return NULL;
	}
	fclose(f);
	*n = (size_t)sz;
	return p;
}

static uint32_t rd32(const uint8_t *b, size_t o) { uint32_t v; memcpy(&v, b + o, 4); return v; }
static uint64_t rd64(const uint8_t *b, size_t o) { uint64_t v; memcpy(&v, b + o, 8); return v; }

static uint32_t crc32(const uint8_t *p, size_t n)
{
	uint32_t c = 0xFFFFFFFFu;
	for (size_t i = 0; i < n; i++) {
		c ^= p[i];
		for (int k = 0; k < 8; k++)
			c = c >> 1 ^ (0xEDB88320u & -(c & 1));
	}
	return ~c;
}

enum { W_NONE, W_COPY, W_FILL, W_SCAN };
struct workload {
	int kind;
	const char *name;
	unsigned long n;        /* dwords in the buffer; n / block workgroups */
	uint32_t count, value;  /* fill: the count in the table, the value the shader writes */
	unsigned rel_at, count_at, vsharp_at;   /* byte offsets in the resource table */
};

struct agc_cs {
	bool has[0x300];
	uint32_t reg[0x300];
	uint32_t dispatch_modifier;
	bool wave32;
};

static int parse_header(const uint8_t *h, size_t n, struct agc_cs *a)
{
	memset(a, 0, sizeof *a);
	if (n < 0x60 || rd32(h, H_MAGIC) != AGC_MAGIC || rd32(h, H_VERSION) != AGC_VERSION) {
		fprintf(stderr, "[error] not an AGC shader header (magic / version)\n");
		return -1;
	}
	if (h[H_TYPE] != 0) {
		fprintf(stderr, "[error] header type %u: only type 0 (compute) is handled\n", h[H_TYPE]);
		return -1;
	}
	size_t sh = H_SH_REGS + rd64(h, H_SH_REGS), sp = H_SPECIALS + rd64(h, H_SPECIALS);
	unsigned nsh = h[H_NUM_SH];
	if (sh + 8u * nsh > n || sp + 0x18 > n || rd32(h, H_HEADER_SIZE) != n) {
		fprintf(stderr, "[error] header tables out of the header block\n");
		return -1;
	}
	for (unsigned k = 0; k < nsh; k++) {
		uint32_t r = rd32(h, sh + 8 * k), v = rd32(h, sh + 8 * k + 4);
		if (r >= 0x300) {
			fprintf(stderr, "[error] SH register offset 0x%x out of the compute range\n", r);
			return -1;
		}
		if (r == SH_CHKSUM)
			continue;
		a->has[r] = true;
		a->reg[r] = v;
	}
	a->dispatch_modifier = rd32(h, sp + 0x10);
	a->wave32 = (a->dispatch_modifier & INIT_CS_W32_EN) != 0;
	const unsigned need[] = { SH_NUM_THREAD_X, SH_NUM_THREAD_Y, SH_NUM_THREAD_Z, SH_PGM_RSRC1, SH_PGM_RSRC2 };
	for (unsigned k = 0; k < sizeof need / sizeof need[0]; k++)
		if (!a->has[need[k]]) {
			fprintf(stderr, "[error] the header does not set SH 0x%x\n", need[k]);
			return -1;
		}
	return 0;
}

int main(int argc, char **argv)
{
	const char *hdr_path = NULL, *code_path = NULL;
	struct workload w = { .kind = W_NONE, .name = "none" };
	bool no_dispatch = false, console_dispatch = false, marker_pop = false, title_sync = false;
	int label_mode = 0;     /* 1 --label-write, 2 --label-control */
	int odd_ib = 0;         /* 1 --odd-ib, 2 --odd-ib-control */
	bool has_word3 = false, has_tmpring = false, reset_queue = false;
	uint32_t word3 = 0, tmpring = 0;
	static const struct option opts[] = {
		{ "hdr", required_argument, 0, 'h' }, { "code", required_argument, 0, 'c' },
		{ "copy", required_argument, 0, 'n' }, { "fill", required_argument, 0, 'f' },
		{ "scan", required_argument, 0, 's' }, { "count", required_argument, 0, 'C' },
		{ "value", required_argument, 0, 'V' }, { "rel-at", required_argument, 0, 'R' },
		{ "count-at", required_argument, 0, 'A' }, { "vsharp-at", required_argument, 0, 'S' },
		{ "no-dispatch", no_argument, 0, 'x' }, { "console-dispatch", no_argument, 0, 'D' },
		{ "marker-pop", no_argument, 0, 'M' }, { "title-sync", no_argument, 0, 'Y' },
		{ "label-write", no_argument, 0, 'L' }, { "label-control", no_argument, 0, 'K' },
		{ "odd-ib", no_argument, 0, 'O' }, { "odd-ib-control", no_argument, 0, 'P' },
		{ "vsharp-word3", required_argument, 0, 'W' }, { "tmpring", required_argument, 0, 'T' },
		{ "reset-queue", no_argument, 0, 'Q' }, { 0, 0, 0, 0 } };
	bool has_count = false;
	for (int o; (o = getopt_long(argc, argv, "", opts, NULL)) != -1;) {
		switch (o) {
		case 'h': hdr_path = optarg; break;
		case 'c': code_path = optarg; break;
		case 'n': w.kind = W_COPY, w.name = "copy", w.n = strtoul(optarg, NULL, 0); break;
		case 'f': w.kind = W_FILL, w.name = "fill", w.n = strtoul(optarg, NULL, 0); break;
		case 's': w.kind = W_SCAN, w.name = "scan", w.n = strtoul(optarg, NULL, 0); break;
		case 'C': w.count = (uint32_t)strtoul(optarg, NULL, 0), has_count = true; break;
		case 'V': w.value = (uint32_t)strtoul(optarg, NULL, 0); break;
		case 'R': w.rel_at = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'A': w.count_at = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'S': w.vsharp_at = (unsigned)strtoul(optarg, NULL, 0); break;
		case 'x': no_dispatch = true; break;
		case 'D': console_dispatch = true; break;
		case 'M': marker_pop = true; break;
		case 'Y': title_sync = true; break;
		case 'L': label_mode = 1; break;
		case 'K': label_mode = 2; break;
		case 'O': odd_ib = 1; break;
		case 'P': odd_ib = 2; break;
		case 'W': has_word3 = true, word3 = (uint32_t)strtoul(optarg, NULL, 0); break;
		case 'T': has_tmpring = true, tmpring = (uint32_t)strtoul(optarg, NULL, 0); break;
		case 'Q': reset_queue = true; break;
		default: return 1;
		}
	}
	if (w.kind == W_FILL && !has_count)
		w.count = (uint32_t)w.n;
	if (!hdr_path || !code_path || (w.kind != W_NONE && !w.n) || w.count > w.n || w.rel_at > 248 ||
	    w.count_at > 252 || w.vsharp_at > 240 || (w.value == POISON && w.kind == W_FILL)) {
		fprintf(stderr, "usage: %s --hdr FILE.hdr --code FILE.code [--no-dispatch]\n"
			"  [--copy N]                                   8 user SGPRs: destination V#, source V#\n"
			"  [--fill N --value V --rel-at O --count-at O [--count C]]   resource table in memory\n"
			"  [--scan N --vsharp-at O]                     resource table in memory, in-place prefix sum\n",
			argv[0]);
		return 1;
	}
	size_t hn = 0, cn = 0;
	uint8_t *h = slurp(hdr_path, &hn), *code = slurp(code_path, &cn);
	struct agc_cs a;
	if (!h || !code || cn % 4 || parse_header(h, hn, &a))
		return 1;
	const uint32_t r1 = a.reg[SH_PGM_RSRC1], r2 = a.reg[SH_PGM_RSRC2], r3 = a.has[SH_PGM_RSRC3] ? a.reg[SH_PGM_RSRC3] : 0;
	printf("[shader] code %zu bytes, CRC-32 %08x; NUM_THREAD %u x %u x %u; RSRC1 %08x RSRC2 %08x RSRC3 %08x; "
	       "dispatch modifier %08x (%s)\n", cn, crc32(code, cn), a.reg[SH_NUM_THREAD_X], a.reg[SH_NUM_THREAD_Y],
	       a.reg[SH_NUM_THREAD_Z], r1, r2, r3, a.dispatch_modifier, a.wave32 ? "wave32" : "wave64");

	/* the SDK description, from the header's registers (field layout: compute.h [M-G10]) */
	struct ariel_cs_desc desc = {
		.code = (const uint32_t *)code,
		.code_bytes = (uint32_t)cn,
		.vgprs = ((r1 & 0x3Fu) + 1) * (a.wave32 ? 8 : 4),
		.user_sgprs = (r2 >> 1) & 0x1Fu,
		.tgid_x = (r2 & RSRC2_TGID_X_EN) != 0,
		.tgid_y = (r2 & RSRC2_TGID_Y_EN) != 0,
		.tgid_z = (r2 & RSRC2_TGID_Z_EN) != 0,
		.tidig_comp_cnt = (r2 >> 11) & 3u,
		.block = { a.reg[SH_NUM_THREAD_X], a.reg[SH_NUM_THREAD_Y], a.reg[SH_NUM_THREAD_Z] },
		.lds_bytes = ((r2 >> 15) & 0x1FFu) * ARIEL_CS_LDS_GRANULE,
		.wave32 = a.wave32,
		.has_mode = true,
		.mode = r1 & ARIEL_RSRC1_MODE_ALLOWED,
	};
	if (r2 & RSRC2_SCRATCH_EN) {
		fprintf(stderr, "[error] the shader uses scratch: not handled\n");
		return 1;
	}
	uint32_t sdk[3];
	if (ariel_cs_rsrc(&desc, sdk)) {
		fprintf(stderr, "[error] the SDK refuses the description derived from the header\n");
		return 1;
	}
	const uint32_t game[3] = { r1, r2, r3 };
	for (int k = 0; k < 3; k++)
		printf("[rsrc] RSRC%d: the SDK computes %08x, the header holds %08x%s\n", k + 1, sdk[k], game[k],
		       sdk[k] == game[k] ? ": equal" : "");
	if (sdk[0] != game[0])
		printf("[rsrc] RSRC1 differs in bits %08x (the header's value is written)\n", sdk[0] ^ game[0]);

	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	if (ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	const unsigned long n = w.n;
	uint64_t bytes = (uint64_t)n * 4;
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, 2 << 20, true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, bytes + (2 << 20), true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, bytes + GUARD_BYTES + (2 << 20), true))
		goto out;
	struct ariel_cs cs;
	if (ariel_cs_load(&cs, &d, &vram, &desc))
		goto out;
	/* the PS5 model: the title's register values as they are; the SDK only placed the code */
	cs.rsrc1 = r1;
	cs.rsrc2 = r2;
	cs.rsrc3 = r3;
	printf("[load] code at 0x%" PRIx64 " (%u bytes with the prefetch padding)\n", cs.va, cs.code_bytes);
	if (w.kind == W_NONE) {
		printf("[ok] header parsed and the shader loaded; no workload asked\n");
		rc = 0;
		goto out;
	}
	const unsigned block = cs.block[0];
	if (cs.block[1] != 1 || cs.block[2] != 1 || !desc.tgid_x || n % block) {
		fprintf(stderr, "[error] the workloads need a 1D shader with TGID_X and N a multiple of %u\n", block);
		goto out;
	}
	const unsigned want_user = w.kind == W_COPY ? 8 : 2;
	if (cs.user_sgprs != want_user) {
		fprintf(stderr, "[error] this workload needs %u user SGPRs; the header has %u\n", want_user, cs.user_sgprs);
		goto out;
	}
	struct ariel_alloc src = { 0 }, dst, srt;
	uint32_t *expect = malloc(bytes), *init = malloc(bytes);
	if (!expect || !init || !ariel_heap_alloc(&readback, bytes + GUARD_BYTES, 1 << 16, &dst) ||
	    !ariel_heap_alloc(&upload, 256, 256, &srt))
		goto out;
	memset(srt.cpu, 0, 256);
	uint32_t user[8] = { (uint32_t)srt.va, (uint32_t)(srt.va >> 32) };
	bool poison = true;     /* the CP fills the destination with POISON before the dispatch */
	switch (w.kind) {
	case W_COPY: {
		if (!ariel_heap_alloc(&upload, bytes, 1 << 16, &src))
			goto out;
		uint32_t *s = src.cpu;
		for (unsigned long i = 0; i < n; i++)
			expect[i] = s[i] = (uint32_t)(i * 0x9E3779B1u) ^ 0x5EED5EEDu;
		struct ariel_buffer_desc vdst, vsrc;
		if (ariel_desc_vertex_buffer(&vdst, dst.va, 4, (uint32_t)n) || ariel_desc_vertex_buffer(&vsrc, src.va, 4, (uint32_t)n))
			goto out;
		memcpy(user, vdst.dw, 16);
		memcpy(user + 4, vsrc.dw, 16);
		if (has_word3) {
			printf("[vsharp] dword 3 of both V#s: %08x (the SDK's %08x)\n", word3, user[3]);
			user[3] = user[7] = word3;
		}
		break;
	}
	case W_FILL: {
		/* the resource table in memory: a 64-bit offset from the table to the buffer, and a count
		 * (where the title's shader reads them: --rel-at, --count-at) */
		uint64_t rel = dst.va - srt.va;
		memcpy((uint8_t *)srt.cpu + w.rel_at, &rel, 8);
		memcpy((uint8_t *)srt.cpu + w.count_at, &w.count, 4);
		for (unsigned long i = 0; i < n; i++)
			expect[i] = i < w.count ? w.value : POISON;
		break;
	}
	case W_SCAN: {
		/* the resource table in memory: the buffer's V# at --vsharp-at; the buffer is scanned in place,
		 * an exclusive prefix sum per workgroup */
		struct ariel_buffer_desc v;
		if (ariel_desc_vertex_buffer(&v, dst.va, 4, (uint32_t)n))
			goto out;
		memcpy((uint8_t *)srt.cpu + w.vsharp_at, v.dw, 16);
		uint32_t *b = dst.cpu;
		for (unsigned long i = 0; i < n; i++)
			b[i] = init[i] = (uint32_t)((i * 2654435761u) >> 7) & 0xFFFFu;
		for (unsigned long g = 0; g < n; g += block) {
			uint32_t acc = 0;
			for (unsigned k = 0; k < block; k++) {
				expect[g + k] = acc;
				acc += init[g + k];
			}
		}
		poison = false;
		break;
	}
	default:
		goto out;
	}
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, 64 << 10, NULL))
		goto out;
	struct ariel_frame fr;
	if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
		rc = 2;
		goto out;
	}
	if (poison)
		ariel_cmd_fill(&fr.cb, dst.va, bytes, POISON, true);
	ariel_cmd_fill(&fr.cb, dst.va + bytes, GUARD_BYTES, MARK, true);
	if (marker_pop) {
		uint32_t *mp = ariel_cmd_reserve(&fr.cb, 3);
		if (!mp)
			goto out;
		mp[0] = 0xc0017904u;
		mp[1] = 0x00000342u;
		mp[2] = 0xc2000000u;
		printf("[marker] the console's pop marker before the dispatch: %08x %08x %08x\n", mp[0], mp[1], mp[2]);
	}
	if (!no_dispatch && !ariel_cmd_dispatch(&fr.cb, &cs, user, (unsigned)(n / block), 1, 1))
		goto out;
	if (!no_dispatch && has_tmpring) {
		/* the 5-dword DISPATCH_DIRECT moved after a COMPUTE_TMPRING_SIZE write */
		uint32_t dpk[5];
		memcpy(dpk, fr.cb.buf + fr.cb.cdw - 5, sizeof dpk);
		fr.cb.cdw -= 5;
		if (!ariel_cmd_set_sh_regs(&fr.cb, 0xB860u, &tmpring, 1))
			goto out;
		uint32_t *dp = ariel_cmd_reserve(&fr.cb, 5);
		if (!dp)
			goto out;
		memcpy(dp, dpk, sizeof dpk);
		printf("[tmpring] COMPUTE_TMPRING_SIZE %08x before the dispatch\n", tmpring);
	}
	if (!no_dispatch && reset_queue) {
		/* the 5-dword DISPATCH_DIRECT moved after the reset words */
		static const uint32_t rq[13] = { 0xffff1000u, 0xc0027904u, 0x342u, 0xce2003ffu, 0,
						 0xc0039f00u, 0, 0, 0x80000000u, 0,
						 0xc0017904u, 0x342u, 0xcea00000u };
		uint32_t dpk[5];
		memcpy(dpk, fr.cb.buf + fr.cb.cdw - 5, sizeof dpk);
		fr.cb.cdw -= 5;
		uint32_t *rp = ariel_cmd_reserve(&fr.cb, 13 + 5);
		if (!rp)
			goto out;
		memcpy(rp, rq, sizeof rq);
		memcpy(rp + 13, dpk, sizeof dpk);
		printf("[reset] title A's sceAgcDcbResetQueue words before the DISPATCH_DIRECT:");
		for (int i = 0; i < 13; i++)
			printf(" %08x", rq[i]);
		printf("\n");
	}
	if (!no_dispatch && console_dispatch) {
		/* ariel_cmd_dispatch() ends with the 5-dword DISPATCH_DIRECT: rewrite it the console's way */
		uint32_t *dp = fr.cb.buf + fr.cb.cdw - 5;
		if (dp[0] != (PM4_PKT3(PM4_OP_DISPATCH_DIRECT, 3) | PM4_SHADER_TYPE_COMPUTE)) {
			fprintf(stderr, "[error] the SDK's dispatch did not end with DISPATCH_DIRECT\n");
			goto out;
		}
		uint32_t sdk_init = dp[4];
		dp[0] = 0xc0031500u;
		dp[4] = (a.dispatch_modifier & 0xa038u) | 0x41u;
		/* USE_THREAD_DIMENSIONS (bit 5, gfx10.json COMPUTE_DISPATCH_INITIATOR): the dimensions are
		 * thread counts (run 20261107-215017-part2: workgroup counts with the bit set ran 1 / 64
		 * of the copy); a title passing that modifier passes threads */
		if (dp[4] & 0x20u)
			dp[1] *= block;
		printf("[dispatch] the console's packet: header %08x, x %u, initiator %08x (the SDK's %08x)\n", dp[0], dp[1],
		       dp[4], sdk_init);
	}
	if (title_sync) {
		static const uint32_t ts[10] = { 0xc0004600u, 0x410u, 0xc0065800u, 0x7fc0u, 0xfffffffeu, 0xffu,
						 1u, 0u, 10u, 0x380u };
		uint32_t *tp = ariel_cmd_reserve(&fr.cb, 10);
		if (!tp)
			goto out;
		memcpy(tp, ts, sizeof ts);
		printf("[sync] title A's event write and acquire after the dispatch:");
		for (int k = 0; k < 10; k++)
			printf(" %08x", tp[k]);
		printf("\n");
	}
	struct ariel_alloc label = { 0 };
	if (label_mode) {
		if (!ariel_heap_alloc(&readback, 256, 256, &label))
			goto out;
		*(volatile uint32_t *)label.cpu = LABEL_INIT;
		uint32_t *lp = ariel_cmd_reserve(&fr.cb, 5);
		if (!lp)
			goto out;
		/* sceAgcDcbWriteData(.., dst 4, policy 0, label, &value, 1, increment 0, writeConfirm 1) as
		 * Ariel writes it: ME, DST_SEL 2 (TC_L2), WR_CONFIRM; the control turns the header into a
		 * NOP of the same size, which the CP skips */
		lp[0] = label_mode == 2 ? PM4_PKT3(PM4_OP_NOP, 3) : PM4_PKT3(0x37u, 3);
		lp[1] = 2u << 8 | 1u << 20;
		lp[2] = (uint32_t)label.va;
		lp[3] = (uint32_t)(label.va >> 32);
		lp[4] = LABEL_VALUE;
		printf("[label] %s after the dispatch: %08x %08x %08x %08x %08x\n",
		       label_mode == 2 ? "control, the WRITE_DATA as a NOP" : "title A's WRITE_DATA to TC_L2", lp[0], lp[1],
		       lp[2], lp[3], lp[4]);
	}
	ariel_cmd_cs_partial_flush(&fr.cb);
	if (ariel_ring_submit(&ring, &fr))
		goto out;
	if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
		rc = 2;
		goto out;
	}
	const volatile uint32_t *o = dst.cpu;
	unsigned long bad = 0, first = 0, nexp = 0;
	for (unsigned long i = 0; i < n; i++) {
		nexp += expect[i] != (poison ? POISON : init[i]);   /* dwords the shader must change */
		if (o[i] != expect[i] && !bad++)
			first = i;
	}
	unsigned long gbad = 0;
	for (unsigned i = 0; i < GUARD_BYTES / 4; i++)
		gbad += o[n + i] != MARK;
	if (no_dispatch) {
		printf("[control] no dispatch: %lu of %lu dwords differ from the expected result (%lu must change)%s\n",
		       bad, n, nexp, bad == nexp && nexp ? ": the check sees a shader that did not run"
							 : ": WARNING, the check missed it");
		rc = bad == nexp && nexp && !gbad ? 0 : 3;
		goto out;
	}
	if (bad)
		printf("[ERROR] %lu of %lu dwords wrong; first at %lu = %08x (expected %08x)\n", bad, n, first, o[first],
		       expect[first]);
	if (gbad)
		printf("[ERROR] %lu guard dwords after the destination changed: out-of-bounds write\n", gbad);
	if (!bad && !gbad)
		printf("[ok] %s: the title's compute shader gave the expected %lu dwords (%lu changed by it; %lu workgroups x "
		       "%u threads); guard intact\n", w.name, n, nexp, n / block, block);
	rc = gbad ? 5 : bad ? 3 : 0;
	if (label_mode) {
		uint32_t got = *(const volatile uint32_t *)label.cpu, want = label_mode == 2 ? LABEL_INIT : LABEL_VALUE;
		printf("[%s] label %08x, expected %08x%s\n", got == want ? "ok" : "ERROR", got, want,
		       label_mode == 2 ? " (the control: the check sees a write that did not happen)" : "");
		if (got != want && !rc)
			rc = 3;
	}
	if (odd_ib) {
		struct ariel_alloc ibm, olabel;
		if (!ariel_heap_alloc(&upload, 1024, 256, &ibm) || !ariel_heap_alloc(&readback, 256, 256, &olabel))
			goto out;
		*(volatile uint32_t *)olabel.cpu = LABEL_INIT;
		uint32_t *ib0 = ibm.cpu, *ib1 = (uint32_t *)((uint8_t *)ibm.cpu + 512 + 16);
		uint64_t ib1_va = ibm.va + 512 + 16;
		ib0[0] = PM4_PKT3(PM4_OP_NOP, 6);
		for (int k = 1; k < 8; k++)
			ib0[k] = 0;
		ib1[0] = PM4_PKT3(PM4_OP_NOP, 0);
		ib1[1] = 0;
		ib1[2] = odd_ib == 2 ? PM4_PKT3(PM4_OP_NOP, 3) : PM4_PKT3(0x37u, 3);
		ib1[3] = 2u << 8 | 1u << 20;
		ib1[4] = (uint32_t)olabel.va;
		ib1[5] = (uint32_t)(olabel.va >> 32);
		ib1[6] = LABEL_VALUE;
		struct amdgpu_cs_ib_info ibs[2] = { { .ib_mc_address = ibm.va, .size = 8 },
						    { .ib_mc_address = ib1_va, .size = 7 } };
		struct amdgpu_cs_request req = { .ip_type = AMDGPU_HW_IP_GFX, .number_of_ibs = 2, .ibs = ibs };
		printf("[odd-ib] two IBs: 8 dwords at 0x%" PRIx64 ", then 7 dwords at 0x%" PRIx64
		       " (%" PRIu64 " mod 32), ending in %s\n", ibm.va, ib1_va, ib1_va % 32,
		       odd_ib == 2 ? "the label write as a NOP (control)" : "the label write");
		int r = amdgpu_cs_submit(d.ctx, 0, &req, 1);
		if (r) {
			printf("[ERROR] the kernel refused the submission: %d (%s)\n", r, strerror(-r));
			rc = 4;
			goto out;
		}
		if (ariel_wait_gfx(&d, req.seq_no, TIMEOUT_NS)) {
			printf("[ERROR] the two-IB submission did not finish\n");
			rc = 2;
			goto out;
		}
		uint32_t got = *(const volatile uint32_t *)olabel.cpu, want = odd_ib == 2 ? LABEL_INIT : LABEL_VALUE;
		printf("[%s] odd IB: label %08x, expected %08x%s\n", got == want ? "ok" : "ERROR", got, want,
		       odd_ib == 2 ? " (the control: the check sees a last packet that did not run)"
				   : " (the CP ran the IB to its last dword)");
		if (got != want && !rc)
			rc = 3;
	}
out:
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	return rc;
}
