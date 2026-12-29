// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceAgc packet writers (sdk/PROPOSAL-agc-runtime.md, option 1A;
 * research/libSceAgc-spec.md). The title records its command buffers itself through these
 * functions; each writes the real GFX10 PM4 packet into the title's memory at the cursor and
 * returns its address. Nothing is translated later: the buffer is submitted where it lies (2A).
 *
 * The command buffer object (Kyty 4733b7e Graphics.cpp:777-830, AnyPS5 6c1efc7 SceTypes.hpp:400,
 * the same layout in both, level 3):
 *   0x00 bottom  0x08 top  0x10 cursor_up  0x18 cursor_down  0x20 callback  0x28 user_data
 *   0x30 reserved_dw (u32)
 * Packets are taken at cursor_up, which moves up; the space is cursor_down - cursor_up less
 * reserved_dw dwords. When a packet does not fit, the library calls the title's
 * callback(buffer, dwords + reserved_dw, user_data); the title moves the cursors to new memory and
 * answers true (both references; AnyPS5 Command/src/Packet.cpp Reserve). What the console does
 * when the callback answers false, or with no callback, no source says: the run stops and says so.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>

#include "agc_private.h"
#include "ariel/cmdbuf.h"
#include "process.h"

struct agc_cb {
	uint32_t *bottom;
	uint32_t *top;
	uint32_t *cursor_up;
	uint32_t *cursor_down;
	bool (*callback)(struct agc_cb *cb, uint32_t dwords, void *user_data);
	void *user_data;
	uint32_t reserved_dw;
};
_Static_assert(__builtin_offsetof(struct agc_cb, callback) == 0x20, "callback");
_Static_assert(__builtin_offsetof(struct agc_cb, reserved_dw) == 0x30, "reserved_dw");

static void cb_stop(const char *fn, const char *why, const struct agc_cb *cb)
{
	char msg[256];
	if (cb)
		snprintf(msg, sizeof msg, "%s: %s (bottom %p top %p up %p down %p reserved %u)\n", fn, why,
			 (void *)cb->bottom, (void *)cb->top, (void *)cb->cursor_up, (void *)cb->cursor_down,
			 cb->reserved_dw);
	else
		snprintf(msg, sizeof msg, "%s: %s\n", fn, why);
	ariel_stop(msg);
}

/* dwords free at the cursor, or -1 when the cursors are not in order. A null cursor_down is the
 * top: title C records a compute buffer with cursor_down 0 (board 20261112-125649-system-cq, its
 * sceAgcDcbCopyData), and AnyPS5 Command/src/Packet.cpp (the room count) reads a null one as top */
static int64_t cb_room(const struct agc_cb *cb)
{
	uint32_t *down = cb->cursor_down ? cb->cursor_down : cb->top;
	if (!(cb->bottom <= cb->cursor_up && cb->cursor_up <= down && down <= cb->top))
		return -1;
	int64_t n = down - cb->cursor_up;
	return n > cb->reserved_dw ? n - cb->reserved_dw : 0;
}

/* n dwords at cursor_up, the title's callback asked for more room when they do not fit */
static uint32_t *cb_alloc(struct agc_cb *cb, uint32_t n, const char *fn)
{
	if (!cb)
		cb_stop(fn, "a null command buffer", NULL);
	int64_t room = cb_room(cb);
	if (room < 0)
		cb_stop(fn, "the cursors are out of order", cb);
	if (room < n) {
		if (!cb->callback)
			cb_stop(fn, "the buffer is full and has no callback", cb);
		if (!cb->callback(cb, n + cb->reserved_dw, cb->user_data))
			cb_stop(fn, "the title's callback found no room", cb);
		room = cb_room(cb);
		if (room < n)
			cb_stop(fn, "the title's callback did not make room", cb);
	}
	uint32_t *p = cb->cursor_up;
	cb->cursor_up += n;
	return p;
}

/*
 * sceAgcCbReleaseMem(buf, action, gcrControl, dst, cachePolicy, address, dataSelect, data,
 *                    gdsOffset, gdsSize, interrupt, interruptContextId)
 * Signature: AnyPS5 Cb/src/Sync.cpp:25, Kyty Graphics.cpp:1763 (the same 12 arguments); title A's
 * wrapper at eboot.bin+0x3a57c0 passes them in that order (dst 1, gdsOffset 0, gdsSize 1).
 * The packet is RELEASE_MEM, 8 dwords [K-NVD]:
 *   dw1 EVENT_TYPE = action, EVENT_INDEX 6 for CS_DONE / PS_DONE and 5 otherwise (mesa
 *       ac_cmdbuf_cp.c ac_emit_cp_release_mem), GCR_CNTL = gcrControl at bits 12-23, CACHE_POLICY
 *       at 25-26;
 *   dw2 DST_SEL at 16, INT_SEL at 24, DATA_SEL at 29;
 *   dw3-4 the address; dw5-6 the data, or for DATA_SEL 5 (GDS) dw_offset | dwords << 16 (mesa
 *       sid.h EOP_DATA_GDS); dw7 INT_CTXID.
 * Field widths as a console wrote them (prosper 3ea5cb9 tests/data/console_oracle/
 * agcbuild.golden.tsv, rows agcbuild_CbReleaseMem_a-c, measured, level 3): gcrControl kept to 12
 * bits, dst to 2, cachePolicy to 2, the address's low two bits cleared, header 0xc0064900, the
 * result the packet's address. Nothing is refused: the console masked these and answered the
 * packet. The interrupt and data selectors are masked to their 3-bit fields [K-NVD] (no measurement
 * covers them).
 */
#define AGC_EVENT_CS_DONE 0x2fu        /* mesa src/amd/registers/gfx10.json VGT_EVENT_TYPE */
#define AGC_EVENT_PS_DONE 0x30u
#define AGC_DATA_SEL_GDS  5u           /* mesa sid.h EOP_DATA_SEL_GDS */

uint32_t *sceAgcCbReleaseMem(struct agc_cb *buf, uint8_t action, uint16_t gcr, uint8_t dst, uint8_t cache_policy,
			     const volatile void *address, uint8_t data_sel, uint64_t data, uint16_t gds_offset,
			     uint16_t gds_size, uint8_t interrupt, uint32_t ctx_id)
{
	ARIEL_CALL_HOT("%p, %#x, %#x, %u, %u, %p, %u, %#llx, %u, %u, %u, %#x", (void *)buf, action, gcr, dst,
		       cache_policy, (const void *)address, data_sel, (unsigned long long)data, gds_offset, gds_size,
		       interrupt, ctx_id);
	uint32_t *p = cb_alloc(buf, 8, __func__);
	uint64_t va = (uint64_t)(uintptr_t)address & ~(uint64_t)3;
	uint32_t sel = data_sel & 7u;
	if (sel == AGC_DATA_SEL_GDS)
		data = (uint32_t)gds_offset | (uint32_t)gds_size << 16;
	unsigned index = (action == AGC_EVENT_CS_DONE || action == AGC_EVENT_PS_DONE) ? 6 : 5;
	p[0] = PM4_PKT3(PM4_OP_RELEASE_MEM, 6);
	p[1] = RELEASE_MEM_EVENT_TYPE(action) | RELEASE_MEM_EVENT_INDEX(index) | (uint32_t)(gcr & 0xfffu) << 12 |
	       RELEASE_MEM_CACHE_POLICY(cache_policy & 3u);
	p[2] = RELEASE_MEM_DST_SEL(dst & 3u) | RELEASE_MEM_INT_SEL(interrupt & 7u) | RELEASE_MEM_DATA_SEL(sel);
	p[3] = (uint32_t)va;
	p[4] = (uint32_t)(va >> 32);
	p[5] = (uint32_t)data;
	p[6] = (uint32_t)(data >> 32);
	p[7] = ctx_id;
	return p;
}

/*
 * sceAgcDcbAcquireMem(buf, engine, cbDbOp, gcrControl, base, sizeBytes, pollCycles)
 * Signature: AnyPS5 DcbFlow/src/Memory.cpp:12. Title A (eboot.bin+0x3ac9dc) passes engine 0,
 * cbDbOp 0, GCR 0x280 (GLK_INV | GL1_INV), its command memory and its size in bytes, 400 cycles.
 * The packet is ACQUIRE_MEM, 8 dwords, the GFX10 layout of the kernel's gfx_v10_0_emit_mem_sync
 * [K-GFX10] and mesa ac_emit_cp_acquire_mem: dw1 ENGINE_SEL at bit 31 (mesa
 * amd_cp_packets_gfx11.h S_581A_ENGINE_SEL; 0 PFP, 1 ME) | CP_COHER_CNTL, dw2 COHER_SIZE and dw3
 * COHER_SIZE_HI (8 bits, gfx10.json) in 256-byte units, dw4 COHER_BASE and dw5 COHER_BASE_HI (8
 * bits) in 256-byte units, dw6 POLL_INTERVAL, dw7 GCR_CNTL.
 * What a console wrote (prosper agcbuild_DcbAcquireMem_a-c, measured, level 3):
 *   - engine kept to bit 0 (dw1 bit 31);
 *   - of cbDbOp's bits 0x66666666 (the ones the rows set), 6, 9, 10, 13, 14, 25 and 26 kept
 *     (0x06006640: CB / DB destination-base and action bits), the others dropped. Kept bits 6-14
 *     are CB0-7_DEST_BASE_ENA and DB_DEST_BASE_ENA (gfx10.json CP_ME_COHER_CNTL), 25-26
 *     CB/DB_ACTION_ENA (CP_COHER_CNTL); the rows tried CB0, 3, 4, 7 and DB. Ariel also keeps the
 *     untried CB1, 2, 5, 6 (bits 7, 8, 11, 12), the same field for the other colour targets, which
 *     PAL's BuildAcquireMemInternal writes as one group on GFX10 (CpMeCoherCntlStallCb): mask
 *     0x06007fc0 (an inference, level 2). Title A passes 0x7fc0; the board takes the packet
 *     (tests/agc/agc_cs --title-sync, 20261107-221221-part2). Any other bit outside 0x66666666 was
 *     never tried: the run stops on one;
 *   - GCR bits 20 and up dropped. The kernel's field is 19 bits (nvd.h
 *     PACKET3_ACQUIRE_MEM__GCR_CNTL, 0x7ffff; AnyPS5 the same): Ariel keeps those. Bit 18 is
 *     GCR_RANGE_IS_PA, a physical-address range, 0 in every row and meaningless for a title's
 *     virtual range: the run stops on it;
 *   - the range rounded out to whole 256-byte blocks: the base down, the end up; base 0 with size 0
 *     is written as base 1, size 0xff_fffffffe (no other base with size 0 was tried: the run stops);
 *   - size 0xffff_ffff_ffff_ffff (no row): title A passes it with base 0x100, a whole range that
 *     would wrap. Ariel writes the console's own whole-range words of the size-0 row (base 1,
 *     size 0xff_fffffffe), which are also what the measured rounding gives with the end clamped
 *     to the 40-bit field (start 1, end 0xff_ffffffff); level 2. Only bases below 0x200 (start 0
 *     or 1) take it; any other wrap stops;
 *   - the poll interval is a stack argument the oracle left undefined: Ariel divides by 40 as
 *     AnyPS5 does (title A's 400 cycles -> 10, the kernel's own POLL_INTERVAL 0xA).
 */
uint32_t *sceAgcDcbAcquireMem(struct agc_cb *buf, uint8_t engine, uint32_t cb_db_op, uint32_t gcr,
			      const volatile void *base, uint64_t size, uint32_t poll_cycles)
{
	ARIEL_CALL_HOT("%p, %u, %#x, %#x, %p, %#llx, %u", (void *)buf, engine, cb_db_op, gcr, (const void *)base,
		       (unsigned long long)size, poll_cycles);
	if (cb_db_op & ~(0x66666666u | 0x7fc0u))
		cb_stop(__func__, "cbDbOp bits no console measurement covers", NULL);
	if (gcr & (1u << 18))
		cb_stop(__func__, "GCR_RANGE_IS_PA (a physical range; no console measurement covers it)", NULL);
	uint64_t b = (uint64_t)(uintptr_t)base, start, units;
	if (size == 0) {
		if (b != 0)
			cb_stop(__func__, "size 0 with a base other than 0 (only base 0 was measured)", NULL);
		start = 1;
		units = 0xfffffffffeull;
	} else if (size == UINT64_MAX && b < 0x200) {
		start = 1;
		units = 0xfffffffffeull;
	} else {
		if (b + size < b || b + size + 255 < b + size)
			cb_stop(__func__, "the range wraps the address space", NULL);
		start = b >> 8;
		units = ((b + size + 255) >> 8) - start;
		if (start >> 40 || units >> 40)
			cb_stop(__func__, "the range does not fit the 40-bit 256-byte fields", NULL);
	}
	if (poll_cycles / 40 > 0xffff)
		cb_stop(__func__, "a poll interval above the 16-bit field", NULL);
	uint32_t *p = cb_alloc(buf, 8, __func__);
	p[0] = PM4_PKT3(PM4_OP_ACQUIRE_MEM, 6);
	p[1] = (uint32_t)(engine & 1u) << 31 | (cb_db_op & 0x06007fc0u);
	p[2] = (uint32_t)units;
	p[3] = (uint32_t)(units >> 32) & 0xffu;
	p[4] = (uint32_t)start;
	p[5] = (uint32_t)(start >> 32) & 0xffu;
	p[6] = poll_cycles / 40;
	p[7] = gcr & 0x7ffffu;
	return p;
}

/*
 * sceAgcDcbSet{Cx,Sh,Uc}RegistersIndirect(buf, regs, count): registers from an array of
 * {u32 offset, u32 value} pairs in the title's memory, read by the command processor when it
 * reaches the packet. Signature: Kyty 4733b7e Graphics.cpp:1874,1899,1924. The packets are LOAD_CONTEXT_REG_INDEX (0x9F), LOAD_SH_REG_INDEX (0x63) and
 * LOAD_UCONFIG_REG_INDEX (0x64) (mesa sid.h for the first two, AMD PAL c5e8000
 * gfx9_plus_merged_pm4_it_opcodes.h for all three) in their offset_and_data form (PAL
 * gfx9_plus_merged_f32_pfp_pm4_packets.h PM4_PFP_LOAD_{CONTEXT,SH,UCONFIG}_REG_INDEX, the same five
 * dwords; gfx9CmdUtil.cpp "offset_and_data: read count pairs of relative offset and value pairs"):
 * dw1 index 0 (direct address; one bit on GFX10.1, two on 10.3, 0 in both) | address bits 2-31,
 * dw2 the address's high half, dw3 data_format 1 at bit 31 with reg_offset 0, dw4 the number of
 * pairs (14 bits). The offsets are relative to the register space: context 0x28000, SH 0xB000,
 * uconfig 0x30000.
 * What a console wrote (prosper 3ea5cb9 agcbuild_DcbSet{Cx,Sh,Uc}RegistersIndirect_a-c, measured,
 * level 3), the same for the three but the opcode: header 0xc0039f00 / 0xc0036300 / 0xc0036400; the
 * address's low two bits cleared, its high half whole; 0x80000000; the count kept to 14 bits;
 * nothing refused. On the board each form is measured (tests/graphics/tri_uv_test,
 * research/libSceAgc-spec/packet-writers.md): context 20261107-213039-phase3 (uv-pairs), SH
 * 20261107-213931-phase3 (uv-shpairs), pairs loaded over a SET_*_REG of other values, every pixel
 * right, the controls seen.
 *
 * Ariel writes the console's words. As an observation it reads the pairs when the packet is
 * written (the CP reads them later, the title may still change them) and logs the first calls;
 * an offset outside the space (gfx10.json: context 0x28000-0x28fff, SH 0xb000-0xbfff, 0x400
 * registers each; uconfig 0x30000-0x3ffff, 0x4000), such as an interpolant descriptor
 * 0x10000000 + n, is reported: the board's CP has no meaning for it.
 */
#define PM4_OP_LOAD_CONTEXT_REG_INDEX  0x9Fu
#define PM4_OP_LOAD_SH_REG_INDEX       0x63u
#define PM4_OP_LOAD_UCONFIG_REG_INDEX  0x64u
#define LOAD_REG_INDEX_OFFSET_AND_DATA (1u << 31)

struct agc_reg_pair {
	uint32_t offset;
	uint32_t value;
};

struct load_kind {
	const char *name;
	uint32_t opcode, space_dw;
	unsigned calls, bad;
};
static struct load_kind g_cx = { "SetCxRegistersIndirect", PM4_OP_LOAD_CONTEXT_REG_INDEX, 0x400u, 0, 0 };
static struct load_kind g_sh = { "SetShRegistersIndirect", PM4_OP_LOAD_SH_REG_INDEX, 0x400u, 0, 0 };
static struct load_kind g_uc = { "SetUcRegistersIndirect", PM4_OP_LOAD_UCONFIG_REG_INDEX, 0x4000u, 0, 0 };

/* [p, p + bytes) mapped in this process (mincore fails with ENOMEM on an unmapped page): the
 * observation must not fault where the console reads nothing */
static bool mapped(const volatile void *p, size_t bytes)
{
	long pg = sysconf(_SC_PAGESIZE);
	uintptr_t a = (uintptr_t)p & ~(uintptr_t)(pg - 1), e = (uintptr_t)p + bytes;
	if (!p || e < (uintptr_t)p)
		return false;
	unsigned char v[64];
	for (; a < e; a += 64 * (uintptr_t)pg) {
		size_t len = e - a < 64 * (uintptr_t)pg ? e - a : 64 * (uintptr_t)pg;
		if (mincore((void *)a, len, v))
			return false;
	}
	return true;
}

static uint32_t *load_regs_index(struct load_kind *k, struct agc_cb *buf, const volatile struct agc_reg_pair *regs,
				 uint32_t count, const char *fn)
{
	uint32_t *p = cb_alloc(buf, 5, fn);
	uint64_t va = (uint64_t)(uintptr_t)regs;
	p[0] = PM4_PKT3(k->opcode, 3);
	p[1] = (uint32_t)va & ~3u;
	p[2] = (uint32_t)(va >> 32);
	p[3] = LOAD_REG_INDEX_OFFSET_AND_DATA;
	p[4] = count & 0x3fffu;

	unsigned call = __atomic_fetch_add(&k->calls, 1, __ATOMIC_RELAXED);
	uint32_t n = count & 0x3fffu, outside = 0, first_bad = 0;
	if (!mapped(regs, (size_t)n * sizeof *regs)) {
		if (call < 8)
			printf("[agc] %s %u: %u pairs at %p, not mapped now (not read)\n", k->name, call, n,
			       (const void *)regs);
		return p;
	}
	for (uint32_t i = 0; i < n; i++)
		if (regs[i].offset >= k->space_dw && !outside++)
			first_bad = regs[i].offset;
	if (outside && __atomic_fetch_add(&k->bad, 1, __ATOMIC_RELAXED) < 8)
		printf("[agc] %s %u: %u of %u offsets outside the register space (first %#x): "
		       "the board's CP has no meaning for them\n", k->name, call, outside, n, first_bad);
	if (call < 8) {
		char line[512];
		int c = snprintf(line, sizeof line, "[agc] %s %u: %u pairs at %p:", k->name, call, n, (const void *)regs);
		for (uint32_t i = 0; i < n && c < (int)sizeof line - 24; i++)
			c += snprintf(line + c, sizeof line - c, " %#x=%#x", regs[i].offset, regs[i].value);
		printf("%s\n", line);
	}
	return p;
}

uint32_t *sceAgcDcbSetCxRegistersIndirect(struct agc_cb *buf, const volatile struct agc_reg_pair *regs, uint32_t count)
{
	ARIEL_CALL_HOT("%p, %p, %u", (void *)buf, (const void *)regs, count);
	return load_regs_index(&g_cx, buf, regs, count, __func__);
}

uint32_t *sceAgcDcbSetShRegistersIndirect(struct agc_cb *buf, const volatile struct agc_reg_pair *regs, uint32_t count)
{
	ARIEL_CALL_HOT("%p, %p, %u", (void *)buf, (const void *)regs, count);
	return load_regs_index(&g_sh, buf, regs, count, __func__);
}

uint32_t *sceAgcDcbSetUcRegistersIndirect(struct agc_cb *buf, const volatile struct agc_reg_pair *regs, uint32_t count)
{
	ARIEL_CALL_HOT("%p, %p, %u", (void *)buf, (const void *)regs, count);
	return load_regs_index(&g_uc, buf, regs, count, __func__);
}

/*
 * sceAgcCbSetShRegisterRangeDirect(buf, offset, values, count): count consecutive SH registers from
 * offset (dwords from 0xB000), the values copied into the packet. Signature: AnyPS5
 * Cb/src/Registers.cpp:25. The packet is SET_SH_REG (opcode 0x76, [K-NVD] PACKET3_SET_SH_REG; the
 * SDK's ariel_cmd_set_sh_regs()): header with count + 1 body dwords, dw1 the offset, then the
 * values. "Cb": the same packet for a draw or a compute command buffer.
 * What a console wrote (prosper agcbuild_CbSetShRegisterRangeDirect_c, measured, level 3):
 * header 0xc0007600 for a count of 0, the offset kept to 16 bits, a count of 0 taken
 * (a 2-dword packet; AnyPS5 refuses it), no shader-type bit in the header; GetSize answered
 * (count + 2) * 4 (agc_size_CbSetShRegisterRangeDirect: 8 for 0, 0x18 for 4). Rows a and b (a
 * bogus values pointer with a count) have no words: the console reads the values.
 * A null values pointer with a count: title B's own wrapper around this call (its executable at
 * +0x16bba20, read 2026-11-09) checks the values pointer for 4-byte alignment only, passes a null
 * one through and hands the returned packet back to its caller, which fills the values itself:
 * the packet reserved, the body left to the title. That pattern only works if the console skips the
 * copy for a null pointer (level 3, read from the title, not measured). Ariel writes the header and
 * the offset and zeroes the body (what the console leaves there is not known; the title writes it).
 * Ariel: as the console. A count above the header's 14-bit field stops the run (not measured).
 */
#define PM4_OP_SET_SH_REG_AGC 0x76u

/*
 * sceAgcCbDispatch(buf, x, y, z, modifier): DISPATCH_DIRECT (opcode 0x15, [K-NVD]
 * PACKET3_DISPATCH_DIRECT): x, y, z, then COMPUTE_DISPATCH_INITIATOR (gfx10.json: bit 0
 * COMPUTE_SHADER_EN, 3 ORDERED_APPEND_ENBL, 4 ORDERED_APPEND_MODE, 5 USE_THREAD_DIMENSIONS,
 * 6 ORDER_MODE, 13 TUNNEL_ENABLE, 15 CS_W32_EN). Signature: AnyPS5 Cb/src/Dispatch.cpp:11; the
 * modifier is the shader's (its specials + 0x10).
 * What a console wrote (prosper agcbuild_CbDispatch_a-c, measured, level 3): header 0xc0031500,
 * x, y, z whole, the initiator (modifier & 0xa038) | 0x41 (AnyPS5 throws on other bits, the console
 * drops them). The header has no SHADER_TYPE bit, which RADV sets on the gfx ring (mesa
 * radv_cmd_buffer.c PKT3_SHADER_TYPE_S(1)). On the board (tests/agc/agc_cs --console-dispatch, run
 * 20261107-215103-part2): that packet runs two of title A's compute shaders right (a 1M-dword copy,
 * a 1024-workgroup prefix sum); with USE_THREAD_DIMENSIONS set the dimensions are thread counts
 * (20261107-215017-part2: workgroup counts ran 1/64 of the copy).
 */
#define PM4_OP_DISPATCH_DIRECT_AGC 0x15u

/*
 * sceAgcDcbPushMarker(buf, str, color) / sceAgcDcbPopMarker(buf): debug markers for a GPU capture.
 * Signatures: AnyPS5 DcbState/src/Marker.cpp:62,66.
 * Pop, what a console wrote (prosper agcbuild_DcbPopMarker_a-c, the same three dwords for any
 * argument): 0xc0017904 0x00000342 0xc2000000, a SET_UCONFIG_REG (0x79) with RESET_FILTER_CAM (bit
 * 2, mesa sid.h PKT3_RESET_FILTER_CAM_S) of SQ_THREAD_TRACE_USERDATA_2 (0x30d08, gfx10.json): the
 * thread-trace user-data port, which RADV writes the same way on GFX10 for its RGP markers (mesa
 * radv_dgc.c dgc_emit_sqtt_userdata). The value's layout is the console's own (not mesa's
 * rgp_sqtt_marker_user_event). With no thread trace running, the board's CP takes it and the work
 * after it runs right (tests/agc/agc_cs --marker-pop, research/libSceAgc-spec/packet-writers.md). Ariel writes it.
 * Push: no console words are known (the oracle has no row: a string pointer is read). Ariel writes
 * a NOP ([K-NVD] PACKET3_NOP, 0x10) carrying the text, NUL-terminated and padded to dwords, which
 * the CP skips; AnyPS5 does the same with flag bits of its own in the header. A deviation of debug
 * data only: a console capture tool would not read it. The color is not encoded (AnyPS5 neither).
 */
#define PM4_OP_NOP_AGC            0x10u
#define AGC_MARKER_TEXT_MAX       0xfff0u      /* bytes; AnyPS5 refuses 0x10000 and up */

/* the push NOP: `len` bytes of text, then a NUL, padded to dwords (the Dcb and Acb forms) */
static uint32_t *marker_text(struct agc_cb *buf, const char *str, size_t len, const char *fn)
{
	uint32_t body = (uint32_t)((len + 1 + 3) / 4);
	uint32_t *p = cb_alloc(buf, body + 1, fn);
	p[0] = PM4_PKT3(PM4_OP_NOP_AGC, body - 1);
	for (uint32_t i = 0; i < body; i++)
		p[1 + i] = 0;
	for (size_t i = 0; i < len; i++)
		((uint8_t *)(p + 1))[i] = (uint8_t)str[i];
	return p;
}

/* a NUL-terminated marker text's length; 0xfff0 bytes or more stop */
static size_t marker_len(const char *str, const char *fn)
{
	size_t len = 0;
	if (str)
		while (len < AGC_MARKER_TEXT_MAX && str[len])
			len++;
	if (str && str[len])
		cb_stop(fn, "a marker text of 0xfff0 bytes or more", NULL);
	return len;
}

/* the pop's words; uc_header 0xc0017904 (Dcb) or 0xc0017900 (Acb), the console's */
static uint32_t *marker_pop(struct agc_cb *buf, uint32_t uc_header, const char *fn)
{
	uint32_t *p = cb_alloc(buf, 3, fn);
	p[0] = uc_header;
	p[1] = 0x00000342u;
	p[2] = 0xc2000000u;
	return p;
}

uint32_t *sceAgcDcbPushMarker(struct agc_cb *buf, const char *str, uint32_t color)
{
	ARIEL_CALL_HOT("%p, \"%s\", %#x", (void *)buf, str ? str : "(null)", color);
	return marker_text(buf, str, marker_len(str, __func__), __func__);
}

uint32_t *sceAgcDcbPopMarker(struct agc_cb *buf)
{
	ARIEL_CALL_HOT("%p", (void *)buf);
	return marker_pop(buf, 0xc0017904u, __func__);
}

/*
 * sceAgcDcbResetQueue(buf, op, state). Signature: AnyPS5 DcbFlow/src/Control.cpp:39, Kyty
 * Graphics.cpp:1806 (the same three arguments).
 * What a console wrote (prosper agcbuild_DcbResetQueue_b), 13 dwords, returning the start of them:
 *   0xffff1000                        a header-only NOP (mesa sid.h PKT3_NOP_PAD);
 *   0xc0027904 0x342 and two values   a thread-trace tag (SET_UCONFIG_REG with RESET_FILTER_CAM of
 *                                     SQ_THREAD_TRACE_USERDATA_2/3, 0x30d08, gfx10.json), the frame
 *                                     sceAgcDcbWaitRegMem uses;
 *   0xc0039f00 0 0 0x80000000 0       LOAD_CONTEXT_REG_INDEX (0x9F, mesa sid.h) in its
 *                                     offset_and_data form with address 0 and no pairs: it loads
 *                                     nothing (PAL PM4_PFP_LOAD_CONTEXT_REG_INDEX, the layout of
 *                                     sceAgcDcbSetCxRegistersIndirect);
 *   0xc0017904 0x342 0xcea00000       the closing tag.
 * No word clears state: the emulators' readings (AnyPS5 a CLEAR_STATE of `state`, Kyty a NOP its
 * own CP model reads as a reset) are not what the console wrote. Where op and state go in the tag
 * is read from that one row: 0xce20 << 16 | op, then state << 2 fit it, and nothing separates that
 * from other readings (level 3). The tag is thread-trace user data, inert without a trace running.
 * The Acb form (agcbuild_AcbResetQueue_b) is the two tags alone, headers 0xc0027900 / 0xc0017900.
 * Title A (eboot.bin+0x11b4128): (buf, 0x3ff, the word sceAgcInit_0090 was given, which a console
 * leaves 0) on each command buffer it has just rewound.
 * Stops: op past 12 bits, state past 4 (AnyPS5's checks; the console's are not known).
 */
uint32_t *sceAgcDcbResetQueue(struct agc_cb *buf, uint32_t op, uint32_t state)
{
	ARIEL_CALL_HOT("%p, %#x, %#x", (void *)buf, op, state);
	if (op > 0xfffu || state > 0xfu)
		cb_stop(__func__, "an op past 12 bits or a state past 4", NULL);
	uint32_t *p = cb_alloc(buf, 13, __func__);
	p[0] = 0xffff1000u;
	p[1] = 0xc0027904u;
	p[2] = 0x342u;
	p[3] = 0xce200000u | op;
	p[4] = state << 2;
	p[5] = 0xc0039f00u;
	p[6] = 0;
	p[7] = 0;
	p[8] = 0x80000000u;
	p[9] = 0;
	p[10] = 0xc0017904u;
	p[11] = 0x342u;
	p[12] = 0xcea00000u;
	return p;
}

/*
 * sceAgcDcbEventWrite(buf, eventType, address): one EVENT_WRITE (0x46, [K-NVD] PACKET3_EVENT_WRITE).
 * Signature: AnyPS5 DcbFlow/src/Sync.cpp:32 (Kyty Graphics.cpp:1996 the same).
 * What a console wrote (prosper agcbuild_DcbEventWrite_a-c): 2 dwords, 0xc0004600 then the event
 * type alone, the address (a non-null value) not written. Event types: VGT_EVENT_TYPE (mesa
 * registers/gfx10.json), 6 bits; above 0x3f stops (AnyPS5 and Kyty refuse it). EVENT_INDEX (bits
 * 8-11, mesa sid.h S_461_EVENT_INDEX):
 *   - CS/VS/PS_PARTIAL_FLUSH (7, 15, 16): 4, as mesa ac_cmdbuf.h ac_cmdbuf_event_write_predicate
 *     and AnyPS5 (0x400) both write. No console row covers them.
 *   - any other event: 0, the console's words. The console writes even SAMPLE_STREAMOUTSTATS1
 *     (row b, type 1) plainly, with no address; AnyPS5's reading of the console's function does
 *     the same for every type but the two below.
 *   - PIXEL_PIPE_STAT_DUMP (0x39): 4 dwords, index 1, then the address the DBs write their
 *     occlusion counts to. nvd.h gives index 1 to "ZPASS_DONE, PIXEL_PIPE_STAT_*"; PAL (MIT, c5e80007
 *     gfx9CmdUtil.cpp BuildSampleEventWrite, gfx9OcclusionQueryPool.cpp Begin / End) writes these words
 *     on GFX10, mesa on GFX11 (radv_query.c; ZPASS_DONE before it). No console row. Each DB writes 64
 *     bits, bit 63 set when written (radv_query.c), at the stride of the PIXEL_PIPE_STAT_CONTROL in the
 *     system's preamble (agc_submit.c ariel_agc_pixel_pipe_stat). An address of 0 or off 8 bytes stops.
 *   - PIXEL_PIPE_STAT_CONTROL (0x38): PAL and mesa write the control word where the address goes;
 *     that the console's argument is that word is not shown, and no title asks: it stops.
 */
#define PM4_OP_EVENT_WRITE_AGC    0x46u

/* the tests' defects, listed at the packets put together dword by dword below */
#ifndef AGC_PKT_MUTATION
#define AGC_PKT_MUTATION 0
#endif
#define PKT_MUT(n) (AGC_PKT_MUTATION == (n))

uint32_t *sceAgcDcbEventWrite(struct agc_cb *buf, uint8_t eventType, const volatile void *address)
{
	ARIEL_CALL_HOT("%p, %#x, %p", (void *)buf, eventType, (const void *)address);
	uint32_t t = eventType;
	if (t > 0x3fu)
		cb_stop(__func__, "an event type above 0x3f (VGT_EVENT_TYPE has 6 bits)", NULL);
	if (t == 0x38u)
		cb_stop(__func__, "PIXEL_PIPE_STAT_CONTROL (0x38): what its argument holds on the console is not known",
			NULL);
	if (t == 0x39u) {
		const uint64_t va = (uint64_t)(uintptr_t)address;
		if (!va || (va & 7u))
			cb_stop(__func__, "PIXEL_PIPE_STAT_DUMP (0x39) to an address of 0 or not on 8 bytes", NULL);
		uint32_t *d = cb_alloc(buf, 4, __func__);
		d[0] = PM4_PKT3(PM4_OP_EVENT_WRITE_AGC, 2);
		d[1] = (PKT_MUT(20) ? 0u : 1u << 8) | t;
		d[2] = (uint32_t)va;
		d[3] = PKT_MUT(21) ? 0u : (uint32_t)(va >> 32);
		return d;
	}
	uint32_t index = (t == 0x07 || t == 0x0f || t == 0x10) ? 4u : 0u;
	uint32_t *p = cb_alloc(buf, 2, __func__);
	p[0] = PM4_PKT3(PM4_OP_EVENT_WRITE_AGC, 0);
	p[1] = (index << 8) | t;
	return p;
}

uint32_t *sceAgcCbDispatch(struct agc_cb *buf, uint32_t x, uint32_t y, uint32_t z, uint32_t modifier)
{
	ARIEL_CALL_HOT("%p, %u, %u, %u, %#x", (void *)buf, x, y, z, modifier);
	uint32_t *p = cb_alloc(buf, 5, __func__);
	p[0] = PM4_PKT3(PM4_OP_DISPATCH_DIRECT_AGC, 3);
	p[1] = x;
	p[2] = y;
	p[3] = z;
	p[4] = (modifier & 0xa038u) | 0x41u;
	return p;
}

static uint32_t *reg_range(uint32_t op, struct agc_cb *buf, uint32_t offset, const uint32_t *values, uint32_t count,
			   const char *fn)
{
	if (count > 0x3fffu)
		cb_stop(fn, "a count above the header's 14-bit field (not measured)", NULL);
	uint32_t *p = cb_alloc(buf, count + 2, fn);
	p[0] = PM4_PKT3(op, count);
	p[1] = offset & 0xffffu;
	for (uint32_t i = 0; i < count; i++)
		p[2 + i] = values ? values[i] : 0;      /* null: reserved for the title (above) */
	return p;
}

uint32_t *sceAgcCbSetShRegisterRangeDirect(struct agc_cb *buf, uint32_t offset, const uint32_t *values, uint32_t count)
{
	ARIEL_CALL_HOT("%p, %#x, %p, %u", (void *)buf, offset, (const void *)values, count);
	return reg_range(PM4_OP_SET_SH_REG_AGC, buf, offset, values, count, __func__);
}

/*
 * sceAgcDcbSetIndexSize_0600(buf, indexSize, cachePolicy, perInstanceObjectId): the index type of
 * the indexed draws that follow. Signature: AnyPS5 DcbDraw/src/IndexBuffer.cpp:38 (the plain
 * sceAgcDcbSetIndexSize at :28 without the third argument).
 * What a console wrote for the plain form (prosper agcbuild_DcbSetIndexSize_a-c): three dwords,
 * 0xc0017a00 0x20000243 and (indexSize & 3) | (cachePolicy & 3) << 6 | 0x400. That is
 * SET_UCONFIG_REG_INDEX (0x7a, mesa sid.h) with index 2 in bits 28-31 of VGT_INDEX_TYPE (0x243 ->
 * 0x3090c, gfx10.json), the packet RADV writes for it on GFX9+ (radv_cmd_buffer.c
 * radeon_set_uconfig_reg_idx(.., R_03090C_VGT_INDEX_TYPE, 2, ..)); the value in the
 * VGT_DMA_INDEX_TYPE layout (gfx10.json): INDEX_TYPE bits 0-1 (0 16-bit, 1 32-bit, 2 8-bit),
 * RDREQ_POLICY bits 6-7 (0 LRU, 1 stream, 2 bypass), REQ_PATH bit 10. RADV writes only INDEX_TYPE;
 * the console's RDREQ_POLICY and REQ_PATH are kept as it writes them. Index type 3 has no enum
 * value (AnyPS5 refuses it): the run stops. perInstanceObjectId: AnyPS5 puts it in bit 14
 * (DISABLE_INSTANCE_PACKING in mesa's GFX10.3 layout, sid.h S_028A7C, not in gfx10.json); no
 * console row: the run stops on a non-zero value.
 */
#define PM4_OP_SET_UCONFIG_REG_INDEX_AGC 0x7au

static uint32_t *index_size(const char *fn, struct agc_cb *buf, uint8_t indexSize, uint8_t cachePolicy)
{
	if ((indexSize & 3u) == 3u)
		cb_stop(fn, "index type 3 (VGT_INDEX_TYPE_MODE has no such value)", NULL);
	uint32_t *p = cb_alloc(buf, 3, fn);
	p[0] = PM4_PKT3(PM4_OP_SET_UCONFIG_REG_INDEX_AGC, 1);
	p[1] = 0x20000243u;
	p[2] = (indexSize & 3u) | (uint32_t)(cachePolicy & 3u) << 6 | 0x400u;
	return p;
}

uint32_t *sceAgcDcbSetIndexSize_0600(struct agc_cb *buf, uint8_t indexSize, uint8_t cachePolicy,
				     uint8_t perInstanceObjectId)
{
	ARIEL_CALL_HOT("%p, %u, %u, %u", (void *)buf, indexSize, cachePolicy, perInstanceObjectId);
	if (perInstanceObjectId)
		cb_stop(__func__, "perInstanceObjectId set: no console words (AnyPS5 alone puts it in bit 14)",
			NULL);
	return index_size(__func__, buf, indexSize, cachePolicy);
}

/* sceAgcDcbSetIndexSize(buf, indexSize, cachePolicy) (NID GIIW2J37e70; title H): the form the
 * console rows above were written by, the same three dwords */
uint32_t *sceAgcDcbSetIndexSize(struct agc_cb *buf, uint8_t indexSize, uint8_t cachePolicy)
{
	ARIEL_CALL_HOT("%p, %u, %u", (void *)buf, indexSize, cachePolicy);
	return index_size(__func__, buf, indexSize, cachePolicy);
}

/*
 * sceAgcDcbSetNumInstances(buf, numInstances): the instance count of the draws that follow.
 * Signature: AnyPS5 DcbDraw/src/Instancing.cpp:11. What a console wrote (prosper
 * agcbuild_DcbSetNumInstances_a-c): two dwords, 0xc0002f00 and the count as it is (the
 * low half of a 64-bit argument): NUM_INSTANCES (0x2f, mesa sid.h PKT3_NUM_INSTANCES), the packet
 * RADV writes before its draws (radv_cmd_buffer.c).
 */
#define PM4_OP_NUM_INSTANCES_AGC 0x2fu

uint32_t *sceAgcDcbSetNumInstances(struct agc_cb *buf, uint32_t numInstances)
{
	ARIEL_CALL_HOT("%p, %u", (void *)buf, numInstances);
	uint32_t *p = cb_alloc(buf, 2, __func__);
	p[0] = PM4_PKT3(PM4_OP_NUM_INSTANCES_AGC, 0);
	p[1] = numInstances;
	return p;
}

/*
 * sceAgcDcbDrawIndex(buf, indexCount, indexAddress, modifier): an indexed draw from an index
 * buffer in the title's memory. Signature: AnyPS5 DcbDraw/src/DrawIndexed.cpp:12.
 * What a console wrote (prosper agcbuild_DcbDrawIndex_a-c): six dwords, 0xc0042700, the count,
 * the address low and high as they are, the count again, and the initiator. That is DRAW_INDEX_2
 * (0x27, mesa sid.h) in the order RADV writes it on GFX10 (radv_cmd_buffer.c: max_index_count,
 * index_va, index_va >> 32, index_count, DI_SRC_SEL_DMA | NOT_EOP), the console putting the count
 * in max_index_count too. The initiator is VGT_DRAW_INITIATOR (gfx10.json): SOURCE_SELECT 0 (DMA),
 * and NOT_EOP (bit 5) from the modifier's bit 8, AnyPS5's reading (Command/src/Draw.cpp
 * DrawInitiator), which gives the three rows. RADV sets NOT_EOP on GFX10 between merged draws
 * ("doesn't work on gfx6-gfx9 and gfx12"). AnyPS5 drops the flag when the modifier's bit 32 is set;
 * no console row covers a bit above 31, so the run stops on one. The other modifier bits (where the
 * vertex and instance offsets live in the user SGPRs, AnyPS5 DrawPatchOffsets) do not reach this
 * packet.
 */
#define PM4_OP_DRAW_INDEX_2_AGC 0x27u

uint32_t *sceAgcDcbDrawIndex(struct agc_cb *buf, uint32_t indexCount, const volatile void *indexAddress,
			     uint64_t modifier)
{
	ARIEL_CALL_HOT("%p, %u, %p, %#llx", (void *)buf, indexCount, (const void *)indexAddress,
		       (unsigned long long)modifier);
	if (modifier >> 32)
		cb_stop(__func__, "modifier bits above 31: no console words", NULL);
	uint64_t a = (uint64_t)(uintptr_t)indexAddress;
	uint32_t *p = cb_alloc(buf, 6, __func__);
	p[0] = PM4_PKT3(PM4_OP_DRAW_INDEX_2_AGC, 4);
	p[1] = indexCount;
	p[2] = (uint32_t)a;
	p[3] = (uint32_t)(a >> 32);
	p[4] = indexCount;
	p[5] = (uint32_t)(modifier >> 3) & 0x20u;
	return p;
}

/*
 * sceAgcDcbDrawIndexAuto(buf, indexCount, modifier): a draw of indexCount vertices with no index
 * buffer. Signature: AnyPS5 DcbDraw/src/DrawIndexed.cpp:22.
 * What a console wrote (prosper agcbuild_DcbDrawIndexAuto_a-c): three dwords, 0xc0012d00, the
 * count, and 2 for each modifier tried. That is DRAW_INDEX_AUTO (0x2D, mesa sid.h
 * PKT3_DRAW_INDEX_AUTO) as RADV writes it (radv_cmd_buffer.c: vertex_count,
 * V_0287F0_DI_SRC_SEL_AUTO_INDEX | use_opaque): SOURCE_SELECT 2 (AUTO_INDEX), and NOT_EOP (bit 5)
 * from the modifier's bit 8 unless its bit 32 is set (AnyPS5 Command/src/Draw.cpp DrawInitiator,
 * which gives the three rows; none of them has bit 8 set). The console took row c's bits above 31,
 * where AnyPS5 refuses bits above 32: Ariel takes them, as the console did.
 */
#define PM4_OP_DRAW_INDEX_AUTO_AGC 0x2du

uint32_t *sceAgcDcbDrawIndexAuto(struct agc_cb *buf, uint32_t indexCount, uint64_t modifier)
{
	ARIEL_CALL_HOT("%p, %u, %#llx", (void *)buf, indexCount, (unsigned long long)modifier);
	uint32_t *p = cb_alloc(buf, 3, __func__);
	p[0] = PM4_PKT3(PM4_OP_DRAW_INDEX_AUTO_AGC, 1);
	p[1] = indexCount;
	p[2] = ((modifier >> 32) & 1u ? 0u : (uint32_t)(modifier >> 3) & 0x20u) | 2u;
	return p;
}

/*
 * sceAgcCbNop(buf, sizeInDwords): padding the command processor skips. Name and NID: prosper
 * hle_agc.cpp ("sceAgcCbNop (LtTouSCZjHM)"); signature AnyPS5 Cb/src/Sync.cpp:13.
 * What a console wrote (prosper agcbuild_CbNop_b, size 1): the one dword 0xffff1000, a NOP (0x10)
 * with count 0x3fff, mesa sid.h PKT3_NOP_PAD, "header-only version". sceAgcCbNopGetSize(4) is 16
 * bytes on a console (agc_size_CbNop_n4): the size counts the whole packet. For 2 to 0x4001 dwords
 * Ariel writes a NOP of that total size ([K-NVD] PACKET3_NOP, count = size - 2) with a zero body
 * (AnyPS5 Command/src/Packet.cpp WriteNop); the body's words on a console are not known, and the CP
 * does not read them. Size 0 and sizes past the 14-bit count stop.
 */
static uint32_t *write_nop(struct agc_cb *buf, uint32_t sizeInDwords, const char *fn)
{
	if (sizeInDwords == 0 || sizeInDwords > 0x4001u)
		cb_stop(fn, "a NOP size of 0 or above 0x4001 dwords", NULL);
	uint32_t *p = cb_alloc(buf, sizeInDwords, fn);
	if (sizeInDwords == 1) {
		p[0] = 0xffff1000u;
		return p;
	}
	p[0] = PM4_PKT3(PM4_OP_NOP_AGC, sizeInDwords - 2);
	for (uint32_t i = 1; i < sizeInDwords; i++)
		p[i] = 0;
	return p;
}

uint32_t *sceAgcCbNop(struct agc_cb *buf, uint32_t sizeInDwords)
{
	ARIEL_CALL_HOT("%p, %u", (void *)buf, sizeInDwords);
	return write_nop(buf, sizeInDwords, __func__);
}

/*
 * sceAgcSetNop(buf, sizeInDwords) (lot 12d-3; title A's eboot.bin +0x3a7c10 jumps to it): the same
 * padding as sceAgcCbNop, written by the same steps (AnyPS5 Patch/src/Nop.cpp hands both to one
 * NOP writer; no console row for this name).
 */
uint32_t *sceAgcSetNop(struct agc_cb *buf, uint32_t sizeInDwords)
{
	ARIEL_CALL_HOT("%p, %u", (void *)buf, sizeInDwords);
	return write_nop(buf, sizeInDwords, __func__);
}

/*
 * sceAgcDcbWriteData(buf, dst, cachePolicy, address, data, numDwords, increment, writeConfirm):
 * the CP writes numDwords dwords, copied into the packet now, to address. Signature: AnyPS5
 * DcbFlow/src/Memory.cpp:59 (Kyty Graphics.cpp:2061 the same arguments).
 * No console words (the oracle has only sceAgcDcbWriteDataGetSize: 16 bytes + 4 per dword,
 * agc_size_DcbWriteData, so the packet is the 4-dword WRITE_DATA head and the data).
 * WRITE_DATA (0x37, [K-NVD] PACKET3_WRITE_DATA) dw1, PAL gfx9_plus_merged_f32_pfp_pm4_packets.h
 * PM4_PFP_WRITE_DATA: dst_sel bits 8-11 (0 register, 2 TC_L2, 5 memory), addr_incr bit 16 (1 =
 * do not increment), wr_confirm bit 20, cache_policy bits 25-26 (LRU, stream, NOA, bypass),
 * engine_sel bits 30-31 (0 ME, 1 PFP); dw2-3 the address. AnyPS5's mapping of the arguments
 * (Command/src/Memory.cpp WriteData), level 2: dst bit 0 -> engine_sel, dst bits 1-4 -> dst_sel,
 * increment -> bit 16 as it is, writeConfirm -> bit 20, cachePolicy -> bits 25-26. RADV writes
 * memory (dst_sel 5) with wr_confirm (mesa ac_emit_cp_write_data). Title A passes dst 4 (ME,
 * dst_sel 2, TC_L2: memory through the L2), which mesa never writes; the board takes it and the
 * dword lands (tests/agc/agc_cs --label-write, control --label-control, 20261107-223021-part2). Ariel
 * takes dst_sel 2 and 5; the others (register, GDS, preemption memory), an unaligned address, a
 * null data pointer, 0 dwords or a packet past the count field stop.
 * Address 0: title A builds a label write with a null address into a scratch command buffer and
 * patches the address later (the pattern prosper's hle_agc.cpp records for another title: a label
 * in a NOP, WriteData / ReleaseMem / WaitRegMem with null addresses, then the *PatchAddress
 * functions). Ariel writes it as it is; the submission must refuse a packet still pointing at 0.
 */
#define PM4_OP_WRITE_DATA_AGC 0x37u

static uint32_t *write_data(struct agc_cb *buf, uint32_t dw1, uint64_t address, const void *data, uint32_t numDwords,
			    const char *fn);

uint32_t *sceAgcDcbWriteData(struct agc_cb *buf, uint8_t dst, uint8_t cachePolicy, uint64_t address,
			     const void *data, uint32_t numDwords, uint8_t increment, uint8_t writeConfirm)
{
	ARIEL_CALL_HOT("%p, %#x, %u, %#llx, %p, %u, %u, %u", (void *)buf, dst, cachePolicy,
		       (unsigned long long)address, data, numDwords, increment, writeConfirm);
	if (dst > 0x1fu || cachePolicy > 3u || increment > 1u || writeConfirm > 1u)
		cb_stop(__func__, "an argument past its field (dst 5 bits, cachePolicy 2, flags 1)", NULL);
	if (((dst >> 1) & 0xfu) != 5u && ((dst >> 1) & 0xfu) != 2u)
		cb_stop(__func__, "a destination other than memory (dst_sel 2 or 5): not taken yet", NULL);
	return write_data(buf, (uint32_t)(dst & 1u) << 30 | (uint32_t)(dst & 0x1eu) << 7 | (uint32_t)increment << 16 |
				       (uint32_t)writeConfirm << 20 | (uint32_t)cachePolicy << 25,
			  address, data, numDwords, __func__);
}

static uint32_t *write_data(struct agc_cb *buf, uint32_t dw1, uint64_t address, const void *data, uint32_t numDwords,
			    const char *fn)
{
	if (!data || numDwords == 0 || numDwords > 0x3ffdu)
		cb_stop(fn, "no data, 0 dwords, or more than the count field holds", NULL);
	if (address & 3u)
		cb_stop(fn, "an address not 4-byte aligned", NULL);
	uint32_t *p = cb_alloc(buf, numDwords + 4u, fn);
	p[0] = PM4_PKT3(PM4_OP_WRITE_DATA_AGC, numDwords + 2u);
	p[1] = dw1;
	p[2] = (uint32_t)address;
	p[3] = (uint32_t)(address >> 32);
	const uint32_t *src = data;
	for (uint32_t i = 0; i < numDwords; i++)
		p[4 + i] = src[i];
	return p;
}

/* the two waits' opcodes, for the writers here and the patches below */
#define PM4_OP_WAIT_REG_MEM_AGC   0x3cu
#define PM4_OP_WAIT_REG_MEM64_AGC 0x93u

/*
 * Packets put together dword by dword (the waits, DMA_DATA, COPY_DATA below;
 * research/clean-room/av-agc/packet-writers.md 3.6-3.8): a writer checks its arguments, lists the dwords and
 * records the list, so the room asked for is always the length of what was listed.
 *
 * AGC_PKT_MUTATION n (above, before sceAgcDcbEventWrite) breaks one rule of these writers (18, 19: one
 * field of sceAgcDcbSetPredication's packet and of the workload markers' ATOMIC_MEM; 20, 21: the event index
 * and the address of sceAgcDcbEventWrite's PIXEL_PIPE_STAT_DUMP) for the tests (test_agc_cb_r<n>, `make -C
 * system check-agc-cb` names the check each one must fail); 0 in every other build.
 */
struct dword_list {
	unsigned n;
	uint32_t dw[16];        /* the longest frame, the 64-bit wait's */
};

static void add(struct dword_list *l, uint32_t dword)
{
	l->dw[l->n++] = dword;
}

static void add64(struct dword_list *l, uint64_t v)
{
	add(l, (uint32_t)v);
	add(l, (uint32_t)(v >> 32));
}

static uint32_t *record(struct agc_cb *buf, const struct dword_list *l, const char *fn)
{
	uint32_t *p = cb_alloc(buf, l->n, fn);
	for (unsigned i = 0; i < l->n; i++)
		p[i] = l->dw[i];
	return p;
}

/* the low `width` bits of v, placed at bit `lsb`: how the console fits an argument to its field */
static uint32_t field(uint32_t v, unsigned lsb, unsigned width)
{
	return (v & ((1u << width) - 1u)) << lsb;
}

enum agc_queue { ON_GRAPHICS, ON_COMPUTE };

/*
 * sceAgcDcbWaitRegMem(buf, size, compareFunction, operation, cachePolicy, address, reference, mask,
 * pollCycles) and sceAgcAcbWaitRegMem (the same without operation): the CP waits until (*address &
 * mask) compares true with reference, 32 bits (size 0) or 64 (size 1).
 *
 * What a console wrote (prosper agcbuild_DcbWaitRegMem_b, agcbuild_AcbWaitRegMem_b, size 1; measured):
 * a thread-trace tag of two registers holding the address, WAIT_REG_MEM64, a closing tag of one; 16
 * dwords. A tag is a SET_UCONFIG_REG (0x79, mesa sid.h:215) of SQ_THREAD_TRACE_USERDATA_2 (0x30d08,
 * gfx10.json) and the register after it, with RESET_FILTER_CAM (header bit 2, sid.h:284) on the
 * graphics queue only; it is inert with no trace running. A size above 1 (rows a and c of both
 * forms) is answered null and nothing is written.
 *   - the tag's first word: 0xc802 << 16 | address bits 32-47; the second the address's low half,
 *     as given (row b: 5);
 *   - WAIT_REG_MEM64 (0x93, PAL gfx9_plus_merged_pm4_it_opcodes.h), fields from mesa
 *     packets/cp_pm4_table_data_gfx11.json: function [2:0], mem_space [5:4] 1, operation [7:6],
 *     engine_sel [9:8] (graphics engines only: the mec table has none), cache_policy [26:25], then
 *     mem_poll_addr_lo [31:3] / hi, reference, mask (64 bits each), poll_interval [15:0];
 *   - operation 3 became 0x140: its bit 0 is ENGINE_SEL (1 the PFP, sid.h:95), bits 1-2 OPERATION;
 *     the cache policy is kept to 2 bits (4 -> 0); the poll address's low bits are cleared (5 -> 0).
 *
 * No console row covers the 32-bit frame. It is the same with WAIT_REG_MEM (0x3c, sid.h:90: address
 * bits 31:2, one dword each for reference and mask), 14 dwords, the 56 bytes
 * sceAgc{Dcb,Acb}WaitOnAddressGetSize answers; its tag 0xc801 (Ariel's reading: 0xc800 closes, 0xc802
 * is the 64-bit wait) and its operation, taken as the 64-bit row shows. The poll interval, a stack
 * argument the rows left undefined, is pollCycles / 40 held at 0xffff, as the console's AcquireMem
 * has it (agcbuild_AcbAcquireMem_a). A null address is written as it is: title A patches it later
 * (sceAgcWaitRegMemPatchAddress).
 * Stops: compare function 7 and up (reserved: it never ends), an operation past its 3 bits.
 */
#define AGC_OP_TRACE_TAG       0x79u            /* SET_UCONFIG_REG */
#define AGC_TRACE_USERDATA_2   0x342u           /* uconfig dword, (0x30d08 - 0x30000) / 4 */
#define AGC_RESET_FILTER_CAM   (1u << 2)
#define AGC_TAG_WAIT32         0xc801u          /* the tag word's high half */
#define AGC_TAG_WAIT64         0xc802u
#define AGC_TAG_WAIT_END       0xc8000000u

static void add_trace_tag(struct dword_list *l, enum agc_queue q, unsigned nregs)
{
	add(l, PM4_PKT3(AGC_OP_TRACE_TAG, nregs) | (q == ON_GRAPHICS ? AGC_RESET_FILTER_CAM : 0u));
	add(l, AGC_TRACE_USERDATA_2);
}

/* the control word's fields common to both queues */
static uint32_t wait_control(uint8_t compare, uint8_t policy, const char *fn)
{
	if (compare > (PKT_MUT(10) ? 7u : 6u))
		cb_stop(fn, "a compare function past 6 (7 is reserved: the wait never ends)", NULL);
	return compare | WAIT_REG_MEM_SPACE_MEM | field(policy, 25, 2);
}

static uint32_t *record_wait(struct agc_cb *buf, enum agc_queue q, bool wide, uint32_t control, uint64_t va,
			     uint64_t reference, uint64_t mask, uint32_t poll_cycles, const char *fn)
{
	const uint32_t kind = wide || PKT_MUT(5) ? AGC_TAG_WAIT64 : AGC_TAG_WAIT32;
	const uint64_t poll_va = PKT_MUT(3) ? va : va & ~(wide ? 7ull : 3ull);
	const uint64_t tag_va = PKT_MUT(4) ? poll_va : va;
	uint32_t interval = PKT_MUT(6) ? poll_cycles >> 4 : poll_cycles / 40u;
	if (interval > 0xffffu && !PKT_MUT(7))
		interval = 0xffffu;
	struct dword_list l = { 0 };

	add_trace_tag(&l, q, 2);
	add(&l, kind << 16 | (uint32_t)(tag_va >> 32 & 0xffffu));
	add(&l, (uint32_t)tag_va);
	if (wide) {
		add(&l, PM4_PKT3(PM4_OP_WAIT_REG_MEM64_AGC, 7));
		add(&l, control);
		add64(&l, poll_va);
		add64(&l, reference);
		add64(&l, mask);
	} else {
		add(&l, PM4_PKT3(PM4_OP_WAIT_REG_MEM_AGC, 5));
		add(&l, control);
		add64(&l, poll_va);
		add(&l, (uint32_t)reference);
		add(&l, (uint32_t)mask);
	}
	add(&l, interval & 0xffffu);
	add_trace_tag(&l, PKT_MUT(8) ? ON_GRAPHICS : q, 1);
	add(&l, AGC_TAG_WAIT_END);
	return record(buf, &l, fn);
}

uint32_t *sceAgcDcbWaitRegMem(struct agc_cb *buf, uint8_t size, uint8_t compareFunction, uint8_t operation,
			      uint8_t cachePolicy, const volatile void *address, uint64_t reference, uint64_t mask,
			      uint32_t pollCycles)
{
	ARIEL_CALL_HOT("%p, %u, %u, %u, %u, %p, %#llx, %#llx, %u", (void *)buf, size, compareFunction, operation,
		       cachePolicy, (const void *)address, (unsigned long long)reference, (unsigned long long)mask,
		       pollCycles);
	if (size > 1u && !PKT_MUT(1))
		return NULL;
	uint32_t control = wait_control(compareFunction, cachePolicy, __func__);
	if (operation > 7u && !PKT_MUT(9))
		cb_stop(__func__, "an operation past 3 bits (engine 1, operation 2)", NULL);
	control |= PKT_MUT(2) ? field(operation, 6, 2) : field(operation, 8, 1) | field(operation >> 1, 6, 2);
	return record_wait(buf, ON_GRAPHICS, size != 0, control, (uint64_t)(uintptr_t)address, reference, mask,
			   pollCycles, __func__);
}

uint32_t *sceAgcAcbWaitRegMem(struct agc_cb *buf, uint8_t size, uint8_t compareFunction, uint8_t cachePolicy,
			      const volatile void *address, uint64_t reference, uint64_t mask, uint32_t pollCycles)
{
	ARIEL_CALL_HOT("%p, %u, %u, %u, %p, %#llx, %#llx, %u", (void *)buf, size, compareFunction, cachePolicy,
		       (const void *)address, (unsigned long long)reference, (unsigned long long)mask, pollCycles);
	if (size > 1u)
		return NULL;
	return record_wait(buf, ON_COMPUTE, size != 0, wait_control(compareFunction, cachePolicy, __func__),
			   (uint64_t)(uintptr_t)address, reference, mask, pollCycles, __func__);
}

/*
 * sceAgcGetDataPacketPayloadAddress_0090(addr, cmd, type): the address of the payload of a data
 * packet the title wrote, stored at *addr; answers 0. Signature: AnyPS5 Misc/src/PacketInfo.cpp:20,
 * Kyty Graphics.cpp:1699, prosper hle_agc.cpp (V++UgBtQhn0). No console words (no oracle row).
 * Type 1 (a register packet): cmd + 2, past the header and the register offset; the three agree.
 * Type 0 (a NOP data packet): the sources differ. AnyPS5 answers cmd + 1 (and null for the
 * header-only 0xffff1000); prosper answers cmd + 2, measured on a running title (another one): with
 * cmd + 1 that title's writes overran a word it keeps in cmd[1] and it failed, with cmd + 2 it ran.
 * Ariel follows the title's behaviour, cmd + 2 (level 2). Title A (eboot.bin+0x3adebd, type 0 from
 * its wrapper's xor edx) asks for the payload of its 10-dword sceAgcCbNop and rounds it up to 8
 * bytes for its fence label: with either answer the label lies in the NOP's body.
 * Stops: a null or unaligned pointer, a word that is not a type-3 packet, a type-0 packet with no
 * dword at cmd + 2 (the header-only NOP, a 2-dword NOP), and other types (prosper refuses them;
 * AnyPS5 answers cmd + 2, no title seen asking).
 */
int sceAgcGetDataPacketPayloadAddress_0090(uint32_t **addr, uint32_t *cmd, int type)
{
	ARIEL_CALL_HOT("%p, %p, %d", (void *)addr, (void *)cmd, type);
	if (!addr || !cmd || ((uintptr_t)addr & 7u) || ((uintptr_t)cmd & 3u))
		cb_stop(__func__, "a null or unaligned pointer", NULL);
	if ((cmd[0] >> 30) != 3u)
		cb_stop(__func__, "the word is not a type-3 PM4 packet", NULL);
	if (type == 0) {
		if (cmd[0] == 0xffff1000u || ((cmd[0] >> 16) & 0x3fffu) < 1u)
			cb_stop(__func__, "a NOP with no dword at cmd + 2", NULL);
	} else if (type != 1) {
		cb_stop(__func__, "a data-packet type other than 0 (NOP) and 1 (registers)", NULL);
	}
	*addr = cmd + 2;
	return 0;
}

/*
 * The fence's address patches. Title A (eboot.bin+0x3aded7..0x3adeed) builds a label write, a
 * release and a wait with null addresses in a scratch buffer, copies them into its command buffer,
 * finds its label (sceAgcGetDataPacketPayloadAddress_0090) and patches the three packets in this
 * order. Signatures and field positions: AnyPS5 Patch/src/WaitRegMem.cpp and
 * QueueEndOfPipeAction.cpp; prosper hle_agc.cpp ~3480 records the same pattern for another title
 * (and checks each packet's header before writing). No console words. Each function checks that
 * the packet is the one Ariel's writer built (header, and for the wait the whole frame) and stops
 * otherwise: a patch that lands on the wrong words would corrupt the stream silently. An unaligned
 * address stops, as in sceAgcDcbWriteData (the wait's writer clears the low bits as the console's
 * does; no console row covers a patch).
 */
int sceAgcWriteDataPatchSetAddressOrOffset(uint32_t *cmd, uint64_t address)
{
	ARIEL_CALL_HOT("%p, %#llx", (void *)cmd, (unsigned long long)address);
	if (!cmd || ((uintptr_t)cmd & 3u) || (cmd[0] & 0xc000ff00u) != (0xc0000000u | PM4_OP_WRITE_DATA_AGC << 8))
		cb_stop(__func__, "not a WRITE_DATA packet", NULL);
	if (address & 3u)
		cb_stop(__func__, "an unaligned address", NULL);
	cmd[2] = (uint32_t)address;
	cmd[3] = (uint32_t)(address >> 32);
	return 0;
}

/* the wait inside the whole frame record_wait writes (both tags, the wait, the closing tag); a stop
 * on anything else. Shared by the address patch and lot 12h's reference / compare patches. */
static uint32_t *wait_frame(uint32_t *cmd, const char *fn)
{
	if (!cmd || ((uintptr_t)cmd & 3u) || (cmd[0] != 0xc0027904u && cmd[0] != 0xc0027900u) || cmd[1] != 0x342u)
		cb_stop(fn, "not the frame sceAgc{Dcb,Acb}WaitRegMem writes", NULL);
	uint32_t flags = cmd[0] & 0xffu;
	uint32_t tag = cmd[2] & 0xffff0000u;
	if (tag != 0xc8010000u && tag != 0xc8020000u)
		cb_stop(fn, "not the frame sceAgcDcbWaitRegMem writes", NULL);
	uint32_t wait = tag == 0xc8020000u ? 9u : 7u;
	uint32_t *w = cmd + 4;
	if (w[0] != PM4_PKT3(wait == 9u ? PM4_OP_WAIT_REG_MEM64_AGC : PM4_OP_WAIT_REG_MEM_AGC, wait - 2u) ||
	    w[wait] != (0xc0017900u | flags) || w[wait + 1u] != 0x342u || w[wait + 2u] != 0xc8000000u)
		cb_stop(fn, "not the frame sceAgcDcbWaitRegMem writes", NULL);
	return w;
}

int sceAgcWaitRegMemPatchAddress(uint32_t *cmd, const volatile void *address)
{
	ARIEL_CALL_HOT("%p, %p", (void *)cmd, (const void *)address);
	uint32_t *w = wait_frame(cmd, __func__);
	uint32_t tag = cmd[2] & 0xffff0000u;
	uint32_t wait = tag == 0xc8020000u ? 9u : 7u;
	uint64_t a = (uint64_t)(uintptr_t)address;
	if (a & (wait == 9u ? 7u : 3u))
		cb_stop(__func__, "an unaligned address", NULL);
	if ((a >> 32) > 0xffffu)
		cb_stop(__func__, "an address past the tag's 48 bits", NULL);
	cmd[2] = tag | (uint32_t)(a >> 32);
	cmd[3] = (uint32_t)a;
	w[2] = (uint32_t)a;
	w[3] = (uint32_t)(a >> 32);
	return 0;
}

int sceAgcQueueEndOfPipeActionPatchAddress(uint32_t *cmd, const volatile void *address)
{
	ARIEL_CALL_HOT("%p, %p", (void *)cmd, (const void *)address);
	if (!cmd || ((uintptr_t)cmd & 3u) || cmd[0] != PM4_PKT3(PM4_OP_RELEASE_MEM, 6))
		cb_stop(__func__, "not the RELEASE_MEM sceAgcCbReleaseMem writes", NULL);
	uint64_t a = (uint64_t)(uintptr_t)address;
	uint32_t sel = (cmd[2] >> 29) & 7u;
	if (a & (sel == 2u || sel == 3u ? 7u : 3u))
		cb_stop(__func__, "an address unaligned for the data size", NULL);
	cmd[3] = (uint32_t)a;
	cmd[4] = (uint32_t)(a >> 32);
	return 0;
}

/*
 * sceAgcDcbSetFlip(buf, videoOutHandle, displayBufferIndex, flipMode, flipArg): the flip the system
 * carries out when the GPU reaches this point of the command buffer. Signature: AnyPS5
 * DcbState/src/Display.cpp, Kyty Graphics.cpp:2134 (the same five arguments).
 * What a console did (prosper agcbuild_DcbSetFlip_a-c, three handles, in a process that seems to
 * have opened no video-out port): answered null and wrote nothing. Ariel does the same for a port
 * that is not open (level 3 for that case). Whether a console writes words for an open port, and
 * which, is not known: both emulators write a NOP of their own (AnyPS5 header 0xc004105c, Kyty
 * IT_NOP / R_FLIP, then handle, index, mode, argument), which their submission reads. Ariel writes
 * its own NOP (agc_private.h: 7 dwords, a magic, then the same fields), which the CP skips and
 * Ariel's submission reads to call the video-out flip once the work before it is done
 * (sdk/PROPOSAL-agc-runtime.md, options 1A and 2A). Title A (eboot.bin+0x11b3f85): port 1, its
 * buffer index, mode 4 (or a mode from its settings), flipArg its frame number with bit 63 set; it
 * ignores the result. Stops: a mode out of 1..6 and an index out of -2..15 (sceVideoOutSubmitFlip's
 * checks). Whether the index names a registered buffer is checked when the flip is carried out (the
 * title may register buffers between recording and submitting).
 */
static uint32_t *flip_packet(const char *fn, struct agc_cb *buf, uint32_t videoOutHandle,
			     int32_t displayBufferIndex, uint32_t flipMode, int64_t flipArg)
{
	if (videoOutHandle > 0x7fffffffu || !ariel_videoout_is_open((int)videoOutHandle))
		return NULL;
	if (flipMode < 1u || flipMode > 6u)
		cb_stop(fn, "a flip mode out of 1..6", NULL);
	if (displayBufferIndex < -2 || displayBufferIndex > 15)
		cb_stop(fn, "a buffer index out of -2..15", NULL);
	uint32_t *p = cb_alloc(buf, AGC_FLIP_DWORDS, fn);
	p[0] = PM4_PKT3(PM4_OP_NOP_AGC, AGC_FLIP_DWORDS - 2u);
	p[1] = AGC_FLIP_MAGIC;
	p[2] = videoOutHandle;
	p[3] = (uint32_t)displayBufferIndex;
	p[4] = flipMode;
	p[5] = (uint32_t)(uint64_t)flipArg;
	p[6] = (uint32_t)((uint64_t)flipArg >> 32);
	return p;
}

uint32_t *sceAgcDcbSetFlip(struct agc_cb *buf, uint32_t videoOutHandle, int32_t displayBufferIndex,
			   uint32_t flipMode, int64_t flipArg)
{
	ARIEL_CALL_HOT("%p, %u, %d, %u, %#llx", (void *)buf, videoOutHandle, displayBufferIndex, flipMode,
		       (unsigned long long)flipArg);
	return flip_packet(__func__, buf, videoOutHandle, displayBufferIndex, flipMode, flipArg);
}

/*
 * sceAgcDcbWaitUntilSafeForRendering(buf, videoOutHandle, displayBufferIndex): the work after this
 * point may write the display buffer only once it is off the screen. Signature: AnyPS5
 * DcbFlow/src/Control.cpp:57 (Kyty has the NID only).
 * What a console did (prosper agcbuild_DcbWaitUntilSafeForRendering_a-c, three handles,
 * in a process that seems to have opened no video-out port): answered null and wrote
 * nothing, as for sceAgcDcbSetFlip. Ariel does the same for a port not open (level 3). What a
 * console writes for an open port is not known: AnyPS5 writes a NOP of its own (header 0xc0021018,
 * then handle, index, 0) that its submission reads. Ariel writes its own private NOP
 * (agc_private.h: 4 dwords, a magic, handle, index), which the CP skips and Ariel's submission
 * reads: the work after it is held until the buffer is neither on the screen nor in a flip not yet
 * shown (sdk/PROPOSAL-agc-runtime.md, 1A and 2A).
 * Stops: an index past 15 (sceVideoOutSubmitFlip's range for a buffer; not known).
 */
static uint32_t *wait_packet(const char *fn, struct agc_cb *buf, uint32_t videoOutHandle,
			     uint32_t displayBufferIndex)
{
	if (videoOutHandle > 0x7fffffffu || !ariel_videoout_is_open((int)videoOutHandle))
		return NULL;
	if (displayBufferIndex > 15u)
		cb_stop(fn, "a display buffer index past 15", NULL);
	uint32_t *p = cb_alloc(buf, AGC_WAIT_DWORDS, fn);
	p[0] = PM4_PKT3(PM4_OP_NOP_AGC, AGC_WAIT_DWORDS - 2u);
	p[1] = AGC_WAIT_MAGIC;
	p[2] = videoOutHandle;
	p[3] = displayBufferIndex;
	return p;
}

uint32_t *sceAgcDcbWaitUntilSafeForRendering(struct agc_cb *buf, uint32_t videoOutHandle, uint32_t displayBufferIndex)
{
	ARIEL_CALL_HOT("%p, %u, %u", (void *)buf, videoOutHandle, displayBufferIndex);
	return wait_packet(__func__, buf, videoOutHandle, displayBufferIndex);
}

/*
 * Batch 1a (docs/DECISIONS.md 2026-11-09, research/import-coverage/status.md): the packets title B asks for
 * that Ariel did not write yet. research/libSceAgc-spec/batch-1a-batch-3-lots-12a-12b.md, "Batch 1a", has the table.
 *
 * Sources, in this order: what a console wrote (prosper 3ea5cb9 tests/data/console_oracle/
 * agcbuild.golden.tsv, rows agcbuild_<function>_a-c, level 3: three calls of each function with
 * the five register arguments given; the rows are not in the repository, THIRD-PARTY.md; stack
 * arguments are left undefined there, so whatever lies in them is level 2); the sizes a console
 * answered (agc_size_* rows of the same file); AnyPS5 6c1efc7 core/libs/prx/libSceAgc (its reading,
 * level 2, file:line below); opcodes and field names from mesa 26.2.6 src/amd/common/sid.h (PKT3_*)
 * and build/src/amd/common/amd_cp_packets_gfx11.h (the S_* fields; mesa has no GFX10 copy of that
 * header, so a field name is GFX11's and its position on gfx1013 is what the console's words show).
 * Where the console masked an argument, Ariel masks it; where no row covers a value, Ariel stops
 * and says so.
 *
 * None of these opcodes is taken yet by Ariel's submission (agc_submit.c refuses an opcode it does
 * not check): a buffer holding one stops there, naming it, until the submission learns it.
 */
#define PM4_OP_SET_BASE_AGC           0x11u   /* sid.h PKT3_SET_BASE */
#define PM4_OP_CLEAR_STATE_AGC        0x12u   /* sid.h PKT3_CLEAR_STATE */
#define PM4_OP_INDEX_BUFFER_SIZE_AGC  0x13u   /* sid.h PKT3_INDEX_BUFFER_SIZE */
#define PM4_OP_DISPATCH_INDIRECT_AGC  0x16u   /* sid.h PKT3_DISPATCH_INDIRECT */
#define PM4_OP_SET_PREDICATION_AGC    0x20u   /* sid.h PKT3_SET_PREDICATION */
#define PM4_OP_COND_EXEC_AGC          0x22u   /* sid.h PKT3_COND_EXEC */
#define PM4_OP_DRAW_INDIRECT_AGC      0x24u   /* sid.h PKT3_DRAW_INDIRECT */
#define PM4_OP_DRAW_INDEX_INDIRECT_AGC 0x25u  /* sid.h PKT3_DRAW_INDEX_INDIRECT */
#define PM4_OP_INDEX_BASE_AGC         0x26u   /* sid.h PKT3_INDEX_BASE */
#define PM4_OP_CONTEXT_CONTROL_AGC    0x28u   /* sid.h PKT3_CONTEXT_CONTROL */
#define PM4_OP_DRAW_INDIRECT_MULTI_AGC 0x2cu  /* sid.h PKT3_DRAW_INDIRECT_MULTI */
#define PM4_OP_DRAW_INDEX_OFFSET_2_AGC 0x35u  /* sid.h PKT3_DRAW_INDEX_OFFSET_2 */
#define PM4_OP_DRAW_INDEX_INDIRECT_MULTI_AGC 0x38u /* sid.h PKT3_DRAW_INDEX_INDIRECT_MULTI */
#define PM4_OP_DRAW_INDEX_MULTI_INST_AGC 0x3au /* the console's opcode; sid.h names 0x3A MPEG_INDEX, GFX6 only */
#define PM4_OP_INDIRECT_BUFFER_AGC    0x3fu   /* sid.h PKT3_INDIRECT_BUFFER */
#define PM4_OP_DMA_DATA_AGC           0x50u   /* sid.h PKT3_DMA_DATA */

/* the packet's header and the room for it: body dwords after the header */
static uint32_t *pkt(struct agc_cb *buf, uint32_t op, uint32_t body, const char *fn)
{
	uint32_t *p = cb_alloc(buf, body + 1u, fn);
	p[0] = PM4_PKT3(op, body - 1u);
	return p;
}

/*
 * sceAgcAcbAcquireMem(buf, gcrControl, base, sizeBytes, pollCycles): ACQUIRE_MEM on the compute
 * queue. Signature: AnyPS5 Acb/src/Memory.cpp:13, which forwards to the Dcb form with engine 1. The
 * console did not (agcbuild_AcbAcquireMem_a-c): dw1 0 (no engine bit, no cbDbOp); the range is the
 * plain 256-byte rounding with no special case (a size of 0 is 1 unit; the base's units are
 * written whole over dw4-5), gcrControl kept to 19 bits, the poll interval pollCycles / 40 clamped
 * to 0xffff. Stops: GCR_RANGE_IS_PA (bit 18, as in the Dcb form), a range that wraps, units past 40
 * bits.
 */
uint32_t *sceAgcAcbAcquireMem(struct agc_cb *buf, uint32_t gcr, const volatile void *base, uint64_t size,
			      uint32_t poll_cycles)
{
	ARIEL_CALL_HOT("%p, %#x, %p, %#llx, %u", (void *)buf, gcr, (const void *)base, (unsigned long long)size,
		       poll_cycles);
	if (gcr & (1u << 18))
		cb_stop(__func__, "GCR_RANGE_IS_PA (a physical range; no console measurement covers it)", NULL);
	uint64_t b = (uint64_t)(uintptr_t)base;
	if (b + size < b || b + size + 255 < b + size)
		cb_stop(__func__, "the range wraps the address space", NULL);
	uint64_t start = b >> 8, units = ((b + size + 255) >> 8) - start;
	if (units >> 40)
		cb_stop(__func__, "a range past the 40-bit size field", NULL);
	uint32_t poll = poll_cycles / 40u > 0xffffu ? 0xffffu : poll_cycles / 40u;
	uint32_t *p = pkt(buf, PM4_OP_ACQUIRE_MEM, 7, __func__);
	p[1] = 0;
	p[2] = (uint32_t)units;
	p[3] = (uint32_t)(units >> 32);
	p[4] = (uint32_t)start;
	p[5] = (uint32_t)(start >> 32);
	p[6] = poll;
	p[7] = gcr & 0x7ffffu;
	return p;
}

/*
 * sceAgcDcbDmaData(buf, engine, dst, dstCachePolicy, dstAddress, src, srcCachePolicy, srcAddress,
 * numBytes, waitForPrevious, writeConfirm, blockEngine) and sceAgcAcbDmaData (the same without engine
 * and blockEngine): DMA_DATA, 7 dwords (the sizes a console answered: 0x1c). Signatures: AnyPS5
 * 6c1efc7; the register arguments fit the console's rows (prosper agcbuild_{Dcb,Acb}DmaData_a-c,
 * measured).
 *
 * Each end of the copy gives a 4-bit selector and a 2-bit cache policy. The rows place the selector's
 * bits 0-1 in the control word (SRC_SEL / DST_SEL) and its bit 2 in the command word (SAS / DAS, the
 * address space); bit 3, which no row sets, is taken as the next pair, SAIC / DAIC (the address does
 * not increment; AnyPS5). The positions, one table entry per end: mesa
 * packets/cp_pm4_table_data_gfx11.json DMA_DATA, sdk/include/ariel/pm4.h, and for GFX10 the kernel's
 * drivers/gpu/drm/amd/amdgpu/nvd.h:208-253 (v6.12), PACKET3_DMA_DATA, which has the same positions (it
 * does not name the command word's bit 31). The other fields: engine
 * bit 0 -> ENGINE_SEL [0], blockEngine -> CP_SYNC [31]; in the command word BYTE_COUNT [25:0],
 * waitForPrevious -> RAW_WAIT [30], writeConfirm -> [31] as it is given (AnyPS5; the bit is mesa's
 * dis_wc, "disable write confirm", and no title call with 1 is recorded). Addresses are written as
 * given (rows). Stops: a flag past 1, a byte count past its 26 bits.
 */
struct dma_end {
	uint8_t selector, policy;
	uint64_t va;
};
struct dma_end_bits {
	uint8_t sel, policy;            /* the control word's fields, 2 bits each */
	uint8_t space, fixed;           /* the command word's bits */
};
static const struct dma_end_bits g_dma_src = { 29, 13, 26, 28 };
static const struct dma_end_bits g_dma_dst = { 20, 25, PKT_MUT(11) ? 26 : 27, 29 };

static uint32_t dma_control(const struct dma_end *e, const struct dma_end_bits *b)
{
	return field(e->selector, b->sel, 2) | field(e->policy, b->policy, 2);
}

static uint32_t dma_command(const struct dma_end *e, const struct dma_end_bits *b)
{
	return field(e->selector >> 2, b->space, 1) | field(e->selector >> 3, b->fixed, 1);
}

static uint32_t *record_dma(struct agc_cb *buf, uint32_t engine_bits, struct dma_end dst, struct dma_end src,
			    uint32_t bytes, uint8_t raw_wait, uint8_t confirm, const char *fn)
{
	if (raw_wait > 1u || confirm > 1u)
		cb_stop(fn, "a flag past 1", NULL);
	if (bytes > DMA_DATA_BYTE_COUNT_MASK && !PKT_MUT(12))
		cb_stop(fn, "a byte count past the 26-bit field", NULL);
	struct dword_list l = { 0 };
	add(&l, PM4_PKT3(PM4_OP_DMA_DATA_AGC, DMA_DATA_BODY_DW - 1u));
	add(&l, engine_bits | dma_control(&src, &g_dma_src) | dma_control(&dst, &g_dma_dst));
	add64(&l, src.va);
	add64(&l, dst.va);
	add(&l, (bytes & DMA_DATA_BYTE_COUNT_MASK) | dma_command(&src, &g_dma_src) | dma_command(&dst, &g_dma_dst) |
			field(raw_wait, PKT_MUT(13) ? 31 : 30, 1) | field(confirm, PKT_MUT(13) ? 30 : 31, 1));
	return record(buf, &l, fn);
}

uint32_t *sceAgcDcbDmaData(struct agc_cb *buf, uint8_t engine, uint8_t dst, uint8_t dstCachePolicy,
			   uint64_t dstAddress, uint8_t src, uint8_t srcCachePolicy, uint64_t srcAddress,
			   uint32_t numBytes, uint8_t waitForPrevious, uint8_t writeConfirm, uint8_t blockEngine)
{
	ARIEL_CALL_HOT("%p, %u, %#x, %u, %#llx, %#x, %u, %#llx, %u, %u, %u, %u", (void *)buf, engine, dst,
		       dstCachePolicy, (unsigned long long)dstAddress, src, srcCachePolicy,
		       (unsigned long long)srcAddress, numBytes, waitForPrevious, writeConfirm, blockEngine);
	if (blockEngine > 1u)
		cb_stop(__func__, "a blockEngine past 1", NULL);
	uint32_t engine_bits = DMA_DATA_ENGINE(engine & 1u) | (blockEngine && !PKT_MUT(14) ? DMA_DATA_CP_SYNC : 0u);
	return record_dma(buf, engine_bits, (struct dma_end){ dst, dstCachePolicy, dstAddress },
			  (struct dma_end){ src, srcCachePolicy, srcAddress }, numBytes, waitForPrevious, writeConfirm,
			  __func__);
}

uint32_t *sceAgcAcbDmaData(struct agc_cb *buf, uint8_t dst, uint8_t dstCachePolicy, uint64_t dstAddress, uint8_t src,
			   uint8_t srcCachePolicy, uint64_t srcAddress, uint32_t numBytes, uint8_t waitForPrevious,
			   uint8_t writeConfirm)
{
	ARIEL_CALL_HOT("%p, %#x, %u, %#llx, %#x, %u, %#llx, %u, %u, %u", (void *)buf, dst, dstCachePolicy,
		       (unsigned long long)dstAddress, src, srcCachePolicy, (unsigned long long)srcAddress, numBytes,
		       waitForPrevious, writeConfirm);
	return record_dma(buf, 0, (struct dma_end){ dst, dstCachePolicy, dstAddress },
			  (struct dma_end){ src, srcCachePolicy, srcAddress }, numBytes, waitForPrevious, writeConfirm,
			  __func__);
}

/*
 * sceAgcDmaDataPatchSetDstAddressOrOffset(cmd, address): the destination of a DMA_DATA written
 * earlier (dw4-5). Signature and words: AnyPS5 Patch/src/Dma.cpp:12. No console words. The header
 * must be the one dma_data writes, or the run stops.
 */
int sceAgcDmaDataPatchSetDstAddressOrOffset(uint32_t *cmd, uint64_t address)
{
	ARIEL_CALL_HOT("%p, %#llx", (void *)cmd, (unsigned long long)address);
	if (!cmd || ((uintptr_t)cmd & 3u) || cmd[0] != PM4_PKT3(PM4_OP_DMA_DATA_AGC, 5))
		cb_stop(__func__, "not a DMA_DATA packet", NULL);
	cmd[4] = (uint32_t)address;
	cmd[5] = (uint32_t)(address >> 32);
	return 0;
}

/*
 * sceAgcAcbEventWrite(buf, eventType, address): EVENT_WRITE on the compute queue. Signature: AnyPS5
 * Acb/src/Sync.cpp:32. The console's words (agcbuild_AcbEventWrite_a-c) are the Dcb form's: 0xc0004600
 * and the type alone, the address not written. EVENT_INDEX 4 for CS_PARTIAL_FLUSH (7)
 * only, AnyPS5's Acb reading (no row); the graphics partial flushes have no meaning on this queue and
 * get 0. Above 0x3f stops as in the Dcb form, and so do PIXEL_PIPE_STAT_CONTROL / DUMP: PAL lets the
 * compute engine sample the pipeline statistics alone (gfx9CmdUtil.cpp BuildSampleEventWrite).
 */
uint32_t *sceAgcAcbEventWrite(struct agc_cb *buf, uint8_t eventType, const volatile void *address)
{
	ARIEL_CALL_HOT("%p, %#x, %p", (void *)buf, eventType, (const void *)address);
	uint32_t t = eventType;
	if (t > 0x3fu || t == 0x38u || t == 0x39u)
		cb_stop(__func__, "an event type above 0x3f, or PIXEL_PIPE_STAT_CONTROL / DUMP", NULL);
	uint32_t *p = pkt(buf, PM4_OP_EVENT_WRITE_AGC, 1, __func__);
	p[1] = (t == 0x07u ? 4u << 8 : 0u) | t;
	return p;
}

/*
 * sceAgcAcbWriteData(buf, dst, cachePolicy, address, data, numDwords, increment, writeConfirm):
 * WRITE_DATA on the compute queue. Signature: AnyPS5 Acb/src/Memory.cpp:57. No console words. On this
 * queue AnyPS5 puts dst at DST_SEL (bits 8-11) as it is, with no engine bit (Command/src/Memory.cpp:67:
 * the compute engine has no PFP, PAL PM4_MEC_WRITE_DATA has no engine_sel). Ariel takes dst 2 (TC_L2)
 * and 5 (memory) as the Dcb form does; anything else stops.
 */
uint32_t *sceAgcAcbWriteData(struct agc_cb *buf, uint8_t dst, uint8_t cachePolicy, uint64_t address, const void *data,
			     uint32_t numDwords, uint8_t increment, uint8_t writeConfirm)
{
	ARIEL_CALL_HOT("%p, %#x, %u, %#llx, %p, %u, %u, %u", (void *)buf, dst, cachePolicy, (unsigned long long)address,
		       data, numDwords, increment, writeConfirm);
	if (cachePolicy > 3u || increment > 1u || writeConfirm > 1u)
		cb_stop(__func__, "an argument past its field (cachePolicy 2 bits, flags 1)", NULL);
	if (dst != 2u && dst != 5u)
		cb_stop(__func__, "a destination other than memory (dst_sel 2 or 5): not taken yet", NULL);
	return write_data(buf, (uint32_t)dst << 8 | (uint32_t)increment << 16 | (uint32_t)writeConfirm << 20 |
				       (uint32_t)cachePolicy << 25,
			  address, data, numDwords, __func__);
}

/* the sizes: 4 bytes per dword of the packets the writers above write, as a console answered
 * (agc_size_CbDispatch, agc_size_CbNop, agc_size_CbSetShRegisterRangeDirect) */
uint32_t sceAgcCbDispatchGetSize(void)
{
	return 20;
}

uint32_t sceAgcCbNopGetSize(uint32_t sizeInDwords)
{
	return sizeInDwords * 4u;
}

uint32_t sceAgcCbSetShRegisterRangeDirectGetSize(uint32_t numValues)
{
	return (numValues + 2u) * 4u;
}

/*
 * Lot 12a, the 40 other GetSize functions (research/libSceAgc-spec/batch-1a-batch-3-lots-12a-12b.md, "Lot 12a"): the bytes the
 * sibling writer puts in the buffer, so the title can reserve room before writing. Every value is a
 * console's answer, prosper 3ea5cb9 agc.golden.tsv row agc_size_<name> (argument 0) and, where the
 * row has one, agc_size_<name>_n4 (argument 4). A row taken with 0 and 4 that gives the same number
 * says the argument does not change the size. What no row covers is AnyPS5's reading (level 2),
 * said at the function. Where Ariel has the sibling writer, test_agc_cb checks that it writes
 * exactly this many bytes.
 */
#define AGC_SIZE(name, bytes) \
	uint32_t name(void) { return bytes; }

AGC_SIZE(sceAgcAcbAcquireMemGetSize, 32)
AGC_SIZE(sceAgcAcbAtomicGdsGetSize, 44)
AGC_SIZE(sceAgcAcbAtomicMemGetSize, 36)
AGC_SIZE(sceAgcAcbCondExecGetSize, 20)
AGC_SIZE(sceAgcAcbCopyDataGetSize, 24)
AGC_SIZE(sceAgcAcbDispatchIndirectGetSize, 16)
AGC_SIZE(sceAgcAcbDmaDataGetSize, 28)            /* the argument changes nothing (rows) */
AGC_SIZE(sceAgcAcbJumpGetSize, 16)
AGC_SIZE(sceAgcAcbPrimeUtcl2GetSize, 20)
AGC_SIZE(sceAgcAcbQueueEndOfShaderActionGetSize, 32)
AGC_SIZE(sceAgcAcbRewindGetSize, 8)
AGC_SIZE(sceAgcCbBranchGetSize, 56)
AGC_SIZE(sceAgcCbCondWriteGetSize, 36)           /* the argument changes nothing (rows) */
AGC_SIZE(sceAgcCbQueueEndOfPipeActionGetSize, 32)
AGC_SIZE(sceAgcDcbAcquireMemGetSize, 32)
AGC_SIZE(sceAgcDcbCopyDataGetSize, 24)
AGC_SIZE(sceAgcDcbDispatchIndirectGetSize, 12)
AGC_SIZE(sceAgcDcbDmaDataGetSize, 28)            /* the argument changes nothing (rows) */
AGC_SIZE(sceAgcDcbDrawIndexAutoGetSize, 12)
AGC_SIZE(sceAgcDcbDrawIndirectGetSize, 20)
AGC_SIZE(sceAgcDcbJumpGetSize, 16)
AGC_SIZE(sceAgcDcbRewindGetSize, 8)
AGC_SIZE(sceAgcDcbSetBaseDrawIndirectArgsGetSize, 16)
AGC_SIZE(sceAgcDcbSetCxRegisterDirectGetSize, 12)
AGC_SIZE(sceAgcDcbSetNumInstancesGetSize, 8)
AGC_SIZE(sceAgcDcbSetPredicationDisableGetSize, 16)
AGC_SIZE(sceAgcDcbSetShRegisterDirectGetSize, 12)
AGC_SIZE(sceAgcDcbSetUcRegisterDirectGetSize, 12)
AGC_SIZE(sceAgcDcbStallCommandBufferParserGetSize, 8)

/* the three indirect register loads: one LOAD_*_REG_INDEX of 5 dwords whatever the count (rows 0
 * and _n4 both 20) */
uint32_t sceAgcDcbSetCxRegistersIndirectGetSize(uint32_t numRegs)
{
	(void)numRegs;
	return 20;
}

uint32_t sceAgcDcbSetShRegistersIndirectGetSize(uint32_t numRegs)
{
	(void)numRegs;
	return 20;
}

uint32_t sceAgcDcbSetUcRegistersIndirectGetSize(uint32_t numRegs)
{
	(void)numRegs;
	return 20;
}

/* the range writer's frame, as for SH above (rows) */
uint32_t sceAgcCbSetUcRegisterRangeDirectGetSize(uint32_t numValues)
{
	return (numValues + 2u) * 4u;
}

/* 12 bytes a register (rows); a count whose size does not fit 32 bits stops, as
 * AnyPS5's (Cb/src/Registers.cpp RegisterListSize) refuses it */
static uint32_t register_list_size(uint32_t numRegs, const char *fn)
{
	if (numRegs > 0xffffffffu / 12u)
		cb_stop(fn, "a register count whose size passes 32 bits", NULL);
	return numRegs * 12u;
}

uint32_t sceAgcCbSetShRegistersDirectGetSize(uint32_t numRegs)
{
	return register_list_size(numRegs, __func__);
}

uint32_t sceAgcCbSetUcRegistersDirectGetSize(uint32_t numRegs)
{
	return register_list_size(numRegs, __func__);
}

/* WRITE_DATA's 4-dword head and the data (rows) */
uint32_t sceAgcDcbWriteDataGetSize(uint32_t numDwords)
{
	return 16u + 4u * numDwords;
}

/* the compute EVENT_WRITE: 8 (row, type 0); AnyPS5 answers 8 for every type (Acb/src/Sync.cpp) */
uint32_t sceAgcAcbEventWriteGetSize(uint8_t eventType)
{
	(void)eventType;
	return 8;
}

/* the graphics EVENT_WRITE: 8 (row, type 0), 16 for PIXEL_PIPE_STAT_DUMP (0x39), the 4 dwords the
 * writer writes. PIXEL_PIPE_STAT_CONTROL (0x38; AnyPS5 answers 16) stops here as it stops there;
 * above 0x3f stops as the writer does. */
uint32_t sceAgcDcbEventWriteGetSize(uint8_t eventType)
{
	if (eventType > 0x3fu)
		cb_stop(__func__, "an event type above 0x3f (VGT_EVENT_TYPE has 6 bits)", NULL);
	if (eventType == 0x38u)
		cb_stop(__func__, "PIXEL_PIPE_STAT_CONTROL (0x38): the writer does not write it", NULL);
	return eventType == 0x39u ? 16 : 8;
}

/* WaitOnAddress: 56 for size 0 (row). Size 1 is 64 and any other size 0 in AnyPS5 (Acb and DcbFlow
 * src/Sync.cpp), not measured: the writer of a size past 1 answers null (AcbWaitRegMem's rows) */
static uint32_t wait_on_address_size(uint32_t size)
{
	return size == 0 ? 56u : size == 1 ? 64u : 0u;
}

uint32_t sceAgcAcbWaitOnAddressGetSize(uint32_t size)
{
	return wait_on_address_size(size);
}

uint32_t sceAgcDcbWaitOnAddressGetSize(uint32_t size)
{
	return wait_on_address_size(size);
}

/*
 * Lot 12e, title D's 22 Dcb GetSize functions: the bytes the sibling writer puts in the buffer, as
 * in Lot 12a. Every value is a console's answer, prosper 3ea5cb9 agc.golden.tsv row
 * agc_size_Dcb<name> (the row passes no argument). Two of them take an argument in AnyPS5
 * (BeginOcclusionQuery, ContextStateOp, below); what no row covers there is AnyPS5's reading
 * (level 2), said at the function. Where Ariel has the sibling writer, test_agc_cb checks that it
 * writes exactly this many bytes.
 */
AGC_SIZE(sceAgcDcbAtomicGdsGetSize, 44)
AGC_SIZE(sceAgcDcbAtomicMemGetSize, 36)
AGC_SIZE(sceAgcDcbCondExecGetSize, 20)
AGC_SIZE(sceAgcDcbDrawIndexGetSize, 24)
AGC_SIZE(sceAgcDcbDrawIndexIndirectGetSize, 20)
/* the three multi draws: the PS5 library derives these from a driver value (title D's fakelib, read
 * only: a call to the import NID VhLnEiTuuWo, unresolved), 2 * X + 10 dwords for the two indirect
 * multi ones and 2 * X + 9 for the instanced one; the console's rows give X = 3. Ariel answers the
 * console's constants. */
AGC_SIZE(sceAgcDcbDrawIndexIndirectMultiGetSize, 64)
AGC_SIZE(sceAgcDcbDrawIndexMultiInstancedGetSize, 60)
AGC_SIZE(sceAgcDcbDrawIndexOffsetGetSize, 20)
AGC_SIZE(sceAgcDcbDrawIndirectMultiGetSize, 64)
AGC_SIZE(sceAgcDcbEndOcclusionQueryGetSize, 16)
AGC_SIZE(sceAgcDcbGetLodStatsGetSize, 20)
AGC_SIZE(sceAgcDcbPrimeUtcl2GetSize, 20)
AGC_SIZE(sceAgcDcbQueueEndOfShaderActionGetSize, 32)
AGC_SIZE(sceAgcDcbSetBaseDispatchIndirectArgsGetSize, 16)
AGC_SIZE(sceAgcDcbSetBoolPredicationEnableGetSize, 16)
AGC_SIZE(sceAgcDcbSetIndexBufferGetSize, 12)
AGC_SIZE(sceAgcDcbSetIndexCountGetSize, 8)
AGC_SIZE(sceAgcDcbSetIndexIndirectArgsGetSize, 16)
AGC_SIZE(sceAgcDcbSetIndexSizeGetSize, 12)
AGC_SIZE(sceAgcDcbSetZPassPredicationEnableGetSize, 16)

/* BeginOcclusionQuery(queryType): 16 (row agc_size_DcbBeginOcclusionQuery, its argument not set:
 * type 0 if the register held 0). Type 1 is 0x120 and any other type 0 in AnyPS5
 * (DcbDraw/src/Stats.cpp:24) and in title D's fakelib (read only: its export ms1xVoZ-Vwc reads the
 * type), not measured on a console. */
uint32_t sceAgcDcbBeginOcclusionQueryGetSize(int32_t queryType)
{
	return queryType == 0 ? 16u : queryType == 1 ? 0x120u : 0u;
}

/* ContextStateOp(operation): 20 (row agc_size_DcbContextStateOp, its argument not set: operation 0
 * if the register held 0). Operations 1 and 2 are 108, 3 is 128 and past 3 is 0 in AnyPS5
 * (DcbState/src/ContextState.cpp:15, which returns 64 bits) and in title D's fakelib (read only: its
 * export H6vHS5cidSA takes the operation into a 4-entry table), not measured; they are the sizes of
 * the _0100 form's words read from the module (research/libSceAgc-spec/context-state-op-and-board.md).
 * sceAgcDcbContextStateOp_0100 below writes exactly these sizes (its CONTEXT_CONTROL as a NOP of
 * the same 3 dwords). */
uint64_t sceAgcDcbContextStateOpGetSize(uint32_t operation)
{
	if (operation > 3u)
		return 0;
	return operation == 0u ? 20u : operation == 3u ? 128u : 108u;
}

/*
 * sceAgcCbSetShRegistersDirect(buf, regs, numRegs): SH registers from {offset, value} pairs, written
 * into the packet now. Signature: AnyPS5 Cb/src/Registers.cpp:37. No console words; the console's
 * size is 12 bytes a register (agc_size_CbSetShRegistersDirect, 0 for none), so Ariel
 * writes one SET_SH_REG of one register (header, offset, value) for each pair, the packet the range
 * writer above writes for a count of 1 (AnyPS5 merges neighbours into ranges, which is no more than
 * that size). The offset kept to 16 bits as in the range writer. 0 registers: nothing written, the
 * cursor answered (AnyPS5). A null array with registers stops.
 */
static uint32_t *reg_list(uint32_t op, struct agc_cb *buf, const volatile struct agc_reg_pair *regs, uint32_t numRegs,
			  const char *fn)
{
	if (!buf)
		cb_stop(fn, "a null command buffer", NULL);
	if (numRegs == 0)
		return buf->cursor_up;
	if (!regs || numRegs > 0x10000u)
		cb_stop(fn, "a null register array, or more than 0x10000 registers", NULL);
	uint32_t *p = cb_alloc(buf, numRegs * 3u, fn);
	for (uint32_t i = 0; i < numRegs; i++) {
		p[3 * i] = PM4_PKT3(op, 1);
		p[3 * i + 1] = regs[i].offset & 0xffffu;
		p[3 * i + 2] = regs[i].value;
	}
	return p;
}

uint32_t *sceAgcCbSetShRegistersDirect(struct agc_cb *buf, const volatile struct agc_reg_pair *regs, uint32_t numRegs)
{
	ARIEL_CALL_HOT("%p, %p, %u", (void *)buf, (const void *)regs, numRegs);
	return reg_list(PM4_OP_SET_SH_REG_AGC, buf, regs, numRegs, __func__);
}

/*
 * Lot 12b (research/libSceAgc-spec/batch-1a-batch-3-lots-12a-12b.md, "Lot 12b"): the direct register writers of the uconfig and
 * context spaces, and four flow packets. Opcodes: mesa src/amd/common/sid.h (PKT3_SET_CONTEXT_REG
 * 0x69, PKT3_SET_UCONFIG_REG 0x79 "GFX7+", PKT3_INDIRECT_BUFFER 0x3F, PKT3_COPY_DATA 0x40,
 * PKT3_COND_WRITE 0x45, PKT3_REWIND 0x59 "GFX8+ [any ring]"); 0x3F with a 14-dword body is
 * COND_INDIRECT_BUFFER (mesa packets/pm4_it_opcodes_gfx11.h). Field positions: mesa
 * packets/cp_pm4_table_data_gfx11.json (the GFX11 table; mesa has no GFX10 one, the fields the
 * console's rows show agree with it).
 *
 * sceAgcCbSetUcRegistersDirect(buf, regs, numRegs): as sceAgcCbSetShRegistersDirect above with
 * SET_UCONFIG_REG (AnyPS5 Cb/src/Registers.cpp:45; agc_size_CbSetUcRegistersDirect:
 * 12 bytes a register). No console words.
 */
#define PM4_OP_SET_CONTEXT_REG_AGC  0x69u
#define PM4_OP_SET_UCONFIG_REG_AGC  0x79u
#define PM4_OP_COPY_DATA_AGC        0x40u
#define PM4_OP_COND_WRITE_AGC       0x45u
#define PM4_OP_REWIND_AGC           0x59u
#define PM4_OP_ATOMIC_MEM_AGC       0x1eu   /* sid.h PKT3_ATOMIC_MEM */
#define PM4_OP_MEM_SEMAPHORE_AGC    0x39u   /* sid.h PKT3_MEM_SEMAPHORE */

uint32_t *sceAgcCbSetUcRegistersDirect(struct agc_cb *buf, const volatile struct agc_reg_pair *regs, uint32_t numRegs)
{
	ARIEL_CALL_HOT("%p, %p, %u", (void *)buf, (const void *)regs, numRegs);
	return reg_list(PM4_OP_SET_UCONFIG_REG_AGC, buf, regs, numRegs, __func__);
}

/*
 * sceAgcCbSetUcRegisterRangeDirect(buf, offset, values, count): the SH range writer's packet with
 * SET_UCONFIG_REG (AnyPS5 Cb/src/Registers.cpp:21). The console (agcbuild_CbSetUcRegisterRangeDirect_c)
 * wrote the SH row's words with opcode 0x79 (header 0xc0007900 for a count of 0).
 */
uint32_t *sceAgcCbSetUcRegisterRangeDirect(struct agc_cb *buf, uint32_t offset, const uint32_t *values, uint32_t count)
{
	ARIEL_CALL_HOT("%p, %#x, %p, %u", (void *)buf, offset, (const void *)values, count);
	return reg_range(PM4_OP_SET_UCONFIG_REG_AGC, buf, offset, values, count, __func__);
}

/*
 * sceAgcDcbSet{Cx,Sh,Uc}RegisterDirect(buf, reg): one register, the {offset, value} pair passed by
 * value (one 8-byte argument; AnyPS5 DcbState/src/Registers.cpp:19,36,53). The console
 * (agcbuild_DcbSet{Cx,Sh,Uc}RegisterDirect_a-c): 0xc0016900 / 0xc0017600 / 0xc0017900, the offset
 * kept to 16 bits, the value whole.
 */
static uint32_t *one_reg(uint32_t op, struct agc_cb *buf, struct agc_reg_pair reg, const char *fn)
{
	uint32_t *p = pkt(buf, op, 2, fn);
	p[1] = reg.offset & 0xffffu;
	p[2] = reg.value;
	return p;
}

uint32_t *sceAgcDcbSetCxRegisterDirect(struct agc_cb *buf, struct agc_reg_pair reg)
{
	ARIEL_CALL_HOT("%p, {%#x, %#x}", (void *)buf, reg.offset, reg.value);
	return one_reg(PM4_OP_SET_CONTEXT_REG_AGC, buf, reg, __func__);
}

uint32_t *sceAgcDcbSetShRegisterDirect(struct agc_cb *buf, struct agc_reg_pair reg)
{
	ARIEL_CALL_HOT("%p, {%#x, %#x}", (void *)buf, reg.offset, reg.value);
	return one_reg(PM4_OP_SET_SH_REG_AGC, buf, reg, __func__);
}

uint32_t *sceAgcDcbSetUcRegisterDirect(struct agc_cb *buf, struct agc_reg_pair reg)
{
	ARIEL_CALL_HOT("%p, {%#x, %#x}", (void *)buf, reg.offset, reg.value);
	return one_reg(PM4_OP_SET_UCONFIG_REG_AGC, buf, reg, __func__);
}

/*
 * sceAgcCbBranch(buf, mode, compareFunction, compareAddress, mask, reference, cachePolicy1, buffer1,
 * sizeInDwords1, cachePolicy2, buffer2, sizeInDwords2): COND_INDIRECT_BUFFER, run buffer 1 or 2 by
 * a 64-bit compare of (*compareAddress & mask) with reference. Signature: AnyPS5 Cb/src/Branch.cpp:12.
 * The console (agcbuild_CbBranch_a-c): 0xc00c3f00 (14 dwords, the size agc_size_CbBranch 56), dw1
 * mode & 3 | (function & 7) << 8, the compare address with its low three bits cleared and its high
 * half, mask and reference whole; the field positions of mesa's table (mode [1:0], function [10:8],
 * compare_addr_lo [31:3]). The buffer arguments are stack arguments the oracle left undefined:
 * AnyPS5's packing (level 2), which the table's fields agree with: dw8-9 buffer 1, dw10 ib_size1
 * [19:0] | cache_policy1 [29:28], dw11-13 the same for buffer 2. The rows' undefined stack held a
 * null buffer 1 with a size, which the console wrote as it was (AnyPS5 refuses it): taken. Stops
 * (no row covers them; AnyPS5 refuses them): a cache policy past 3, a size past 20 bits, a buffer
 * that is not 4-byte aligned. The submission does not take this packet yet (it does not follow the
 * buffers it may run).
 */
static void branch_target(const volatile uint32_t *b, uint32_t size, uint8_t policy, const char *fn)
{
	if (policy > 3u || size > 0xfffffu || ((uintptr_t)b & 3u))
		cb_stop(fn, "a buffer argument no console row covers (cache policy past 3, size past 20 bits, or "
			"an unaligned buffer)", NULL);
}

uint32_t *sceAgcCbBranch(struct agc_cb *buf, uint8_t mode, uint8_t compareFunction,
			 const volatile uint64_t *compareAddress, uint64_t mask, uint64_t reference,
			 uint8_t cachePolicy1, const volatile uint32_t *buffer1, uint32_t sizeInDwords1,
			 uint8_t cachePolicy2, const volatile uint32_t *buffer2, uint32_t sizeInDwords2)
{
	ARIEL_CALL_HOT("%p, %u, %u, %p, %#llx, %#llx, %u, %p, %u, %u, %p, %u", (void *)buf, mode, compareFunction,
		       (const void *)compareAddress, (unsigned long long)mask, (unsigned long long)reference,
		       cachePolicy1, (const void *)buffer1, sizeInDwords1, cachePolicy2, (const void *)buffer2,
		       sizeInDwords2);
	branch_target(buffer1, sizeInDwords1, cachePolicy1, __func__);
	branch_target(buffer2, sizeInDwords2, cachePolicy2, __func__);
	uint64_t a = (uint64_t)(uintptr_t)compareAddress, b1 = (uint64_t)(uintptr_t)buffer1,
		 b2 = (uint64_t)(uintptr_t)buffer2;
	uint32_t *p = pkt(buf, PM4_OP_INDIRECT_BUFFER_AGC, 13, __func__);
	p[1] = (mode & 3u) | (uint32_t)(compareFunction & 7u) << 8;
	p[2] = (uint32_t)a & ~7u;
	p[3] = (uint32_t)(a >> 32);
	p[4] = (uint32_t)mask;
	p[5] = (uint32_t)(mask >> 32);
	p[6] = (uint32_t)reference;
	p[7] = (uint32_t)(reference >> 32);
	p[8] = (uint32_t)b1;
	p[9] = (uint32_t)(b1 >> 32);
	p[10] = sizeInDwords1 | (uint32_t)cachePolicy1 << 28;
	p[11] = (uint32_t)b2;
	p[12] = (uint32_t)(b2 >> 32);
	p[13] = sizeInDwords2 | (uint32_t)cachePolicy2 << 28;
	return p;
}

/*
 * sceAgcCbCondWrite(buf, compareFunction, writeSpace, writeAddress, writeData, pollAddress,
 * reference, mask): COND_WRITE, write writeData if (*pollAddress & mask) compares with reference.
 * Signature: AnyPS5 Cb/src/Branch.cpp:31. The console (agcbuild_CbCondWrite_a-c): 0xc0074500 (9
 * dwords, agc_size_CbCondWrite 36), dw1 (function & 7) | 0x10 (POLL_SPACE memory) | (writeSpace &
 * 3) << 8, the poll address whole, reference, mask, the write address whole, the data; mesa's
 * table: function [2:0], poll_space [4], write_space [9:8] (0 register, 1 memory, 2 scratch).
 * Nothing refused: AnyPS5 refuses a function past 6 and any space but memory, the console masks
 * them. reference and mask are stack arguments (rows: whatever lay there), in AnyPS5's order. The
 * submission checks the spaces it can follow.
 */
uint32_t *sceAgcCbCondWrite(struct agc_cb *buf, uint32_t compareFunction, uint32_t writeSpace,
			    const volatile void *writeAddress, uint32_t writeData, const volatile void *pollAddress,
			    uint32_t reference, uint32_t mask)
{
	ARIEL_CALL_HOT("%p, %u, %u, %p, %#x, %p, %#x, %#x", (void *)buf, compareFunction, writeSpace,
		       (const void *)writeAddress, writeData, (const void *)pollAddress, reference, mask);
	uint64_t w = (uint64_t)(uintptr_t)writeAddress, q = (uint64_t)(uintptr_t)pollAddress;
	uint32_t *p = pkt(buf, PM4_OP_COND_WRITE_AGC, 8, __func__);
	p[1] = (compareFunction & 7u) | 0x10u | (writeSpace & 3u) << 8;
	p[2] = (uint32_t)q;
	p[3] = (uint32_t)(q >> 32);
	p[4] = reference;
	p[5] = mask;
	p[6] = (uint32_t)w;
	p[7] = (uint32_t)(w >> 32);
	p[8] = writeData;
	return p;
}

/*
 * sceAgcDcbCopyData / sceAgcAcbCopyData(buf, dst, dstCachePolicy, dstAddress, src, srcCachePolicy,
 * srcAddressOrImmediate, itemSize, writeConfirm): COPY_DATA (0x40, mesa sid.h:98), 6 dwords (the sizes
 * a console answered: 0x18). Signatures: AnyPS5 6c1efc7; the register arguments fit the console's
 * rows (prosper agcbuild_{Dcb,Acb}CopyData_a-c, measured). Control word (sid.h:99-115, the policies
 * from packets/cp_pm4_table_data_gfx11.json): SRC_SEL [3:0], DST_SEL [11:8], src_cache_policy
 * [14:13], COUNT_SEL [16] = itemSize (1: 64 bits), WR_CONFIRM [20], dst_cache_policy [26:25], and on
 * the graphics queue ENGINE [30] (1 the PFP).
 *
 * The queues number the ends differently. On the compute queue dst and src are the packet's
 * selectors, 4 bits each. On the graphics queue the selector starts at bit 1 (dst >> 1, src >> 1)
 * and bit 0 of src names the engine (AnyPS5; no row has an odd src, but the console's wait puts its
 * operation's bit 0 there too). The source and the destination are written as given; an immediate
 * (SRC_SEL 5) keeps its 64 bits also with a 32-bit item, of which the CP reads the low dword.
 * Stops: itemSize or writeConfirm past 1.
 */
static uint32_t *record_copy(struct agc_cb *buf, uint32_t selectors, uint8_t dst_policy, uint64_t dst, uint8_t src_policy,
			     uint64_t src, uint8_t item, uint8_t confirm, const char *fn)
{
	if ((item > 1u && !PKT_MUT(15)) || confirm > 1u)
		cb_stop(fn, "an item size or a write confirm past 1", NULL);
	struct dword_list l = { 0 };
	add(&l, PM4_PKT3(PM4_OP_COPY_DATA_AGC, 4));
	add(&l, selectors | field(src_policy, 13, 2) | field(dst_policy, 25, 2) | (item ? COPY_DATA_COUNT_SEL : 0u) |
			(confirm ? COPY_DATA_WR_CONFIRM : 0u));
	add64(&l, PKT_MUT(16) && !item ? (uint32_t)src : src);
	add64(&l, dst);
	return record(buf, &l, fn);
}

uint32_t *sceAgcDcbCopyData(struct agc_cb *buf, uint8_t dst, uint8_t dstCachePolicy, uint64_t dstAddress, uint8_t src,
			    uint8_t srcCachePolicy, uint64_t srcAddressOrImmediate, uint8_t itemSize,
			    uint8_t writeConfirm)
{
	ARIEL_CALL_HOT("%p, %#x, %u, %#llx, %#x, %u, %#llx, %u, %u", (void *)buf, dst, dstCachePolicy,
		       (unsigned long long)dstAddress, src, srcCachePolicy, (unsigned long long)srcAddressOrImmediate,
		       itemSize, writeConfirm);
	uint32_t selectors = COPY_DATA_SRC_SEL(src >> 1) | COPY_DATA_DST_SEL(dst >> 1) |
			     (PKT_MUT(17) ? 0u : field(src, 30, 1));
	return record_copy(buf, selectors, dstCachePolicy, dstAddress, srcCachePolicy, srcAddressOrImmediate, itemSize,
			   writeConfirm, __func__);
}

uint32_t *sceAgcAcbCopyData(struct agc_cb *buf, uint8_t dst, uint8_t dstCachePolicy, uint64_t dstAddress, uint8_t src,
			    uint8_t srcCachePolicy, uint64_t srcAddressOrImmediate, uint8_t itemSize,
			    uint8_t writeConfirm)
{
	ARIEL_CALL_HOT("%p, %#x, %u, %#llx, %#x, %u, %#llx, %u, %u", (void *)buf, dst, dstCachePolicy,
		       (unsigned long long)dstAddress, src, srcCachePolicy, (unsigned long long)srcAddressOrImmediate,
		       itemSize, writeConfirm);
	return record_copy(buf, COPY_DATA_SRC_SEL(src) | COPY_DATA_DST_SEL(dst), dstCachePolicy, dstAddress,
			   srcCachePolicy, srcAddressOrImmediate, itemSize, writeConfirm, __func__);
}

/*
 * sceAgcDcbRewind(buf, initialState): REWIND, which holds the CP's prefetch at it until its VALID bit
 * (mesa's table: valid [31]) is set. Signature and words: AnyPS5 DcbFlow/src/Control.cpp:49 and
 * Command/src/Control.cpp:14, (initialState & 1) << 31, level 2: no console words; the console's
 * size is 8 (agc_size_DcbRewind), these two dwords.
 */
uint32_t *sceAgcDcbRewind(struct agc_cb *buf, uint32_t initialState)
{
	ARIEL_CALL_HOT("%p, %u", (void *)buf, initialState);
	uint32_t *p = pkt(buf, PM4_OP_REWIND_AGC, 1, __func__);
	p[1] = (initialState & 1u) << 31;
	return p;
}

/*
 * sceAgcDcbCondExec(buf, address, numDwords): COND_EXEC, the next numDwords dwords run only if the
 * dword at address is not 0. Signature: AnyPS5 DcbFlow/src/Sync.cpp:13. The console
 * (agcbuild_DcbCondExec_a-c): 0xc0032200, the address with its low two bits cleared, its high half
 * whole, 0, the count kept to 14 bits; the body mesa writes on GFX7+ (ac_cmdbuf_cp.c
 * ac_emit_cp_cond_exec).
 */
uint32_t *sceAgcDcbCondExec(struct agc_cb *buf, const volatile uint32_t *address, uint32_t numDwords)
{
	ARIEL_CALL_HOT("%p, %p, %u", (void *)buf, (const void *)address, numDwords);
	uint64_t a = (uint64_t)(uintptr_t)address;
	uint32_t *p = pkt(buf, PM4_OP_COND_EXEC_AGC, 4, __func__);
	p[1] = (uint32_t)a & ~3u;
	p[2] = (uint32_t)(a >> 32);
	p[3] = 0;
	p[4] = numDwords & 0x3fffu;
	return p;
}

/*
 * sceAgcDcbContextStateOp_0100(buf, operation): the console's four context-state operations
 * (sdk/PROPOSAL-context-state.md, option C-A, approved; signature AnyPS5 DcbState/src/ContextState.cpp:28).
 * The words: the libSceAgc module of title D's dump, its _0100
 * (research/libSceAgc-spec/context-state-op-and-board.md, "sceAgcDcbContextStateOp_0100, the four
 * operations"), dword for dword except CONTEXT_CONTROL:
 *   op 0  R                                          5 dwords, 20 bytes
 *   op 1  S(1), CC 0 0x80018001, CLEAR_STATE 1       27 dwords, 108 bytes
 *   op 2  CC 0 0x80018003, S(2), CLEAR_STATE 2       27 dwords, 108 bytes
 *   op 3  S(3), CC 0 0x80018001, CLEAR_STATE 1, R    32 dwords, 128 bytes
 *   op > 3  CLEAR_STATE (op & 0xf), the answer null (the plain form's rows a and c, which the
 *         module's _0100 shares)
 * the sizes sceAgcDcbContextStateOpGetSize answers. CLEAR_STATE's body is the CP's cmd [3:0]: 1
 * push_state, 2 pop_state (mesa cp_pm4_table_data_gfx11.json, pfp CLEAR_STATE; the gfx11 table).
 *   S(op), 22 dwords, on the library's label (agc_private.h struct agc_ctx_mem):
 *     COND_EXEC on label + (op 1 or 3 ? 0 : 4), 8 dwords (the sceAgcDcbCondExec words above);
 *     RELEASE_MEM, the words sceAgcCbReleaseMem(buf, 0x28, 0, 1, 3, 0, 0, 0, 0, 0, 4, 0) writes
 *     (BOTTOM_OF_PIPE_TS, event index 5, cache policy 3, DST_SEL 1, INT_SEL 4, no data: by the
 *     fields of linux nvd.h PACKET3_RELEASE_MEM_* 0x06000528 0x04010000 0 0 0 0, the words that ran on
 *     the board, tests/core/ctxstate_probe.c) with its last dword's low 28 bits 0x08100000 + (op & 0xfffff);
 *     ATOMIC_MEM, 9 dwords: 0x40000267 (atomic 0x67, command 2, bit 30), the
 *     label, the 64-bit source 1 for ops 1 and 3 and 0x100000000 for 2, compare 0, loop interval
 *     0x190 >> 6 = 6.
 *   R, 5 dwords: LOAD_CONTEXT_REG_INDEX (0x9f) on the library's list, the address's low two bits
 *     cleared, its high half, 0x80000000 (OFFSET_AND_DATA), the count kept to 14 bits: the words
 *     sceAgcDcbSetCxRegistersIndirect writes.
 * CC (CONTEXT_CONTROL 0 0x80018001 / 0x80018003, 3 dwords) is NOT written: a type-3 NOP of the same
 * 3 dwords (PM4_PKT3(NOP, 1), 0, 0) takes its place, so the sizes and every other word's place
 * stay the console's (decision G1 of the proposal; AnyPS5 fills the whole operation with NOPs,
 * ContextState.cpp:15-60). Why: those shadow enables from a user IB froze the BC-250 and amdgpu
 * sets up no CP shadow memory on GFX10 (docs/BOARD-FACTS/hardware-ngg-cp-shaders.md, "The
 * context-state packets", case cc); the push, the pop, the list and the label block without them
 * passed on the board (tests/core/ctxstate_probe.c, full-nocc and push-2sub, which builds these
 * same words). The deviation: docs/PS5-ALIGNMENT.md.
 * The answer for operations 0-3: the first dword written (the module's answer was not read).
 * Stops: no sceAgcInit* yet (the module faults on a null record: the label, and for 0 and 3 the
 * list), and operations 0 and 3 with no list for the first sceAgcInit*'s version (agc.c).
 */
struct agc_ctx_mem ariel_agc_ctx;

static void ctx_need(uint32_t operation, const char *fn)
{
	char why[200];
	const struct agc_ctx_mem *m = &ariel_agc_ctx;
	if (!__atomic_load_n(&m->ready, __ATOMIC_ACQUIRE)) {
		snprintf(why, sizeof why, "operation %u before any sceAgcInit (the library's label and defaults list "
			 "are set up there; the console's module faults on a null record)", operation);
		cb_stop(fn, why, NULL);
	}
	if ((operation == 0u || operation == 3u) && !m->list_va) {
		snprintf(why, sizeof why, "operation %u loads the defaults list, which Ariel does not build for "
			 "sceAgcInit version %u (%s)", operation, m->version,
			 m->version < 11u || m->version == 12u ?
			 "the module patches offset 0x212 for it by an import not identified" : "no table for that version");
		cb_stop(fn, why, NULL);
	}
}

/* S(op) at p, 22 dwords (above) */
static void ctx_s(uint32_t *p, uint32_t op)
{
	bool push = op == 1u || op == 3u;
	uint64_t label = ariel_agc_ctx.label_va, cond = label + (push ? 0u : 4u);
	uint64_t src = push ? 1u : 0x100000000ull;
	p[0] = PM4_PKT3(PM4_OP_COND_EXEC_AGC, 3);
	p[1] = (uint32_t)cond & ~3u;
	p[2] = (uint32_t)(cond >> 32);
	p[3] = 0;
	p[4] = 8;
	p[5] = PM4_PKT3(PM4_OP_RELEASE_MEM, 6);
	p[6] = RELEASE_MEM_EVENT_TYPE(0x28u) | RELEASE_MEM_EVENT_INDEX(5) | RELEASE_MEM_CACHE_POLICY(3);
	p[7] = RELEASE_MEM_DST_SEL(1) | RELEASE_MEM_INT_SEL(4) | RELEASE_MEM_DATA_SEL(0);
	p[8] = p[9] = p[10] = p[11] = 0;
	p[12] = 0x08100000u + (op & 0xfffffu);
	p[13] = PM4_PKT3(PM4_OP_ATOMIC_MEM_AGC, 7);
	p[14] = 0x40000267u;
	p[15] = (uint32_t)label;
	p[16] = (uint32_t)(label >> 32);
	p[17] = (uint32_t)src;
	p[18] = (uint32_t)(src >> 32);
	p[19] = 0;
	p[20] = 0;
	p[21] = 6;
}

/* CC's place: a NOP of 3 dwords; CLEAR_STATE `cmd`: 2 dwords; R: 5 dwords */
static void ctx_cc_nop(uint32_t *p)
{
	p[0] = PM4_PKT3(PM4_OP_NOP_AGC, 1);
	p[1] = p[2] = 0;
}

static void ctx_clear(uint32_t *p, uint32_t cmd)
{
	p[0] = PM4_PKT3(PM4_OP_CLEAR_STATE_AGC, 0);
	p[1] = cmd;
}

static void ctx_r(uint32_t *p)
{
	uint64_t list = ariel_agc_ctx.list_va;
	p[0] = PM4_PKT3(PM4_OP_LOAD_CONTEXT_REG_INDEX, 3);
	p[1] = (uint32_t)list & ~3u;
	p[2] = (uint32_t)(list >> 32);
	p[3] = 0x80000000u;
	p[4] = ariel_agc_ctx.count & 0x3fffu;
}

uint32_t *sceAgcDcbContextStateOp_0100(struct agc_cb *buf, uint32_t operation)
{
	ARIEL_CALL_HOT("%p, %u", (void *)buf, operation);
	if (operation > 3u) {
		ctx_clear(cb_alloc(buf, 2, __func__), operation & 0xfu);
		return NULL;
	}
	ctx_need(operation, __func__);
	static const uint32_t dwords[4] = { 5, 27, 27, 32 };
	uint32_t *p = cb_alloc(buf, dwords[operation], __func__);
	switch (operation) {
	case 0:
		ctx_r(p);
		break;
	case 1:
		ctx_s(p, 1);
		ctx_cc_nop(p + 22);
		ctx_clear(p + 25, 1);
		break;
	case 2:
		ctx_cc_nop(p);
		ctx_s(p + 3, 2);
		ctx_clear(p + 25, 2);
		break;
	case 3:
		ctx_s(p, 3);
		ctx_cc_nop(p + 22);
		ctx_clear(p + 25, 1);
		ctx_r(p + 27);
		break;
	}
	return p;
}

/*
 * sceAgcDcbDispatchIndirect(buf, dataOffsetInBytes, flags): a dispatch whose group counts the CP reads
 * at the base set by SET_BASE plus the offset. Signature: AnyPS5 DcbFlow/src/Dispatch.cpp:12. The
 * console (agcbuild_DcbDispatchIndirect_a-c): 0xc0011600, the offset as it is, (flags & 0xa038) | 0x41,
 * sceAgcCbDispatch's initiator.
 */
uint32_t *sceAgcDcbDispatchIndirect(struct agc_cb *buf, uint32_t dataOffsetInBytes, uint32_t flags)
{
	ARIEL_CALL_HOT("%p, %#x, %#x", (void *)buf, dataOffsetInBytes, flags);
	uint32_t *p = pkt(buf, PM4_OP_DISPATCH_INDIRECT_AGC, 2, __func__);
	p[1] = dataOffsetInBytes;
	p[2] = (flags & 0xa038u) | 0x41u;
	return p;
}

/*
 * The indirect draws. Where the CP writes the vertex offset, the instance offset, the draw index
 * and the start index: SH register locations taken from the modifier (AnyPS5 Command/src/Draw.cpp:7-29,
 * which the console's rows confirm): stage = modifier bits 29-31, base 0x10c for stages 3 and 5 and
 * 0x8c for the others; vertex offset = bit 0 ? base + bits 9-13 : 0x280; instance offset = bit 2 ?
 * base + bits 19-23 : 0x280; draw index = bit 3 ? base + bits 24-28 : 0x280. 0x280 is what the
 * console writes for "none" (rows a-c of every draw below). The initiator: NOT_EOP (bit 5) from the
 * modifier's bit 8 unless its bit 32 is set, as in sceAgcDcbDrawIndex (the
 * DrawIndexOffset rows agree), SOURCE_SELECT 2 for the non-indexed ones. The console takes modifier
 * bits above 32, where AnyPS5 refuses them.
 *
 * The start index is the console's alone (AnyPS5 has no such field): for DrawIndexIndirect, modifier
 * bit 1 puts base + bits 14-18 in dw2's high half and sets bit 28 of dw3; with
 * modifier bit 1 clear neither is written. Mesa's GFX11 header names the same positions in
 * DRAW_INDEX_INDIRECT_MULTI START_INDX_LOC (S_382, dw2 16-31) and START_INDX_ENABLE (S_384, bit
 * 28); Ariel puts them there in the multi form too (no row sets the multi form's modifier, a stack
 * argument: by analogy, not measured).
 */
static uint32_t draw_loc(uint64_t modifier, unsigned enable, unsigned shift)
{
	uint32_t m = (uint32_t)modifier, stage = m >> 29;
	if (!(m >> enable & 1u))
		return 0x280u;
	return (stage == 3u || stage == 5u ? 0x10cu : 0x8cu) + (m >> shift & 0x1fu);
}

static uint32_t draw_start_index(uint64_t modifier)
{
	return modifier & 2u ? draw_loc(modifier, 1, 14) << 16 : 0u;
}

static uint32_t draw_initiator(uint64_t modifier, bool indexed)
{
	return ((modifier >> 32) & 1u ? 0u : (uint32_t)(modifier >> 3) & 0x20u) | (indexed ? 0u : 2u);
}

/* DRAW_INDIRECT / DRAW_INDEX_INDIRECT: signatures AnyPS5 DcbDraw/src/DrawNonIndexed.cpp:12 and
 * DrawIndexed.cpp:38; the console (agcbuild_DcbDrawIndirect_a-c, agcbuild_DcbDrawIndexIndirect_a-c):
 * 5 dwords, the offset as it is (an unaligned one taken), the two locations, the initiator */
static uint32_t *draw_indirect(struct agc_cb *buf, bool indexed, uint32_t offset, uint64_t modifier, const char *fn)
{
	uint32_t *p = pkt(buf, indexed ? PM4_OP_DRAW_INDEX_INDIRECT_AGC : PM4_OP_DRAW_INDIRECT_AGC, 4, fn);
	p[1] = offset;
	p[2] = draw_loc(modifier, 0, 9) | (indexed ? draw_start_index(modifier) : 0u);
	p[3] = draw_loc(modifier, 2, 19) | (indexed && (modifier & 2u) ? 1u << 28 : 0u);
	p[4] = draw_initiator(modifier, indexed);
	return p;
}

uint32_t *sceAgcDcbDrawIndirect(struct agc_cb *buf, uint32_t dataOffsetInBytes, uint64_t modifier)
{
	ARIEL_CALL_HOT("%p, %#x, %#llx", (void *)buf, dataOffsetInBytes, (unsigned long long)modifier);
	return draw_indirect(buf, false, dataOffsetInBytes, modifier, __func__);
}

uint32_t *sceAgcDcbDrawIndexIndirect(struct agc_cb *buf, uint32_t dataOffsetInBytes, uint64_t modifier)
{
	ARIEL_CALL_HOT("%p, %#x, %#llx", (void *)buf, dataOffsetInBytes, (unsigned long long)modifier);
	return draw_indirect(buf, true, dataOffsetInBytes, modifier, __func__);
}

/*
 * DRAW_INDIRECT_MULTI / DRAW_INDEX_INDIRECT_MULTI in the console's thread-trace frame. Signatures:
 * AnyPS5 DcbDraw/src/DrawNonIndexed.cpp:22 and DrawIndexed.cpp:48 (dataOffsetInBytes, countIndirect,
 * maxCountOrCount, countAddress, strideInBytes, modifier). The console (agcbuild_DcbDrawIndirectMulti_
 * a-c, agcbuild_DcbDrawIndexIndirectMulti_a-c), 16 dwords: SET_UCONFIG_REG 0xc0017904 0x342 with
 * 0xc6000008 (non-indexed) / 0xc6000005 (indexed), the packet (header 0xc0082c00 / 0xc0083800), and
 * 0xc0017904 0x342 0xc6000000. The packet: the offset, the vertex location (| the start index for
 * the indexed one), the instance location, the control word (draw index location | USE_VGPRS bit 27
 * from modifier bit 4 | COUNT_INDIRECT_ENABLE bit 30 from countIndirect bit 0 | DRAW_INDEX_ENABLE bit
 * 31 from modifier bit 3; S_384 / S_2C4 in mesa's GFX11 header, AnyPS5 DrawIndexed.cpp:59), the
 * count, the count address and the stride as they are (a countIndirect with bit 0 clear sets
 * nothing), the initiator. The modifier is a stack argument in the rows (0 there): its bits are
 * AnyPS5's reading, level 2.
 */
static uint32_t *draw_indirect_multi(struct agc_cb *buf, bool indexed, uint32_t offset, uint32_t countIndirect,
				     uint32_t maxCount, const volatile void *countAddress, uint32_t stride,
				     uint64_t modifier)
{
	const char *fn = indexed ? "sceAgcDcbDrawIndexIndirectMulti" : "sceAgcDcbDrawIndirectMulti";
	uint64_t a = (uint64_t)(uintptr_t)countAddress;
	uint32_t m = (uint32_t)modifier;
	uint32_t *p = cb_alloc(buf, 16, fn);
	p[0] = 0xc0017904u;
	p[1] = 0x342u;
	p[2] = indexed ? 0xc6000005u : 0xc6000008u;
	p[3] = PM4_PKT3(indexed ? PM4_OP_DRAW_INDEX_INDIRECT_MULTI_AGC : PM4_OP_DRAW_INDIRECT_MULTI_AGC, 8);
	p[4] = offset;
	p[5] = draw_loc(modifier, 0, 9) | (indexed ? draw_start_index(modifier) : 0u);
	p[6] = draw_loc(modifier, 2, 19);
	p[7] = draw_loc(modifier, 3, 24) | (m & 0x10u) << 23 | (countIndirect & 1u) << 30 | (m & 8u) << 28 |
	       (indexed && (m & 2u) ? 1u << 28 : 0u);
	p[8] = maxCount;
	p[9] = (uint32_t)a;
	p[10] = (uint32_t)(a >> 32);
	p[11] = stride;
	p[12] = draw_initiator(modifier, indexed);
	p[13] = 0xc0017904u;
	p[14] = 0x342u;
	p[15] = 0xc6000000u;
	return p;
}

uint32_t *sceAgcDcbDrawIndirectMulti(struct agc_cb *buf, uint32_t dataOffsetInBytes, uint32_t countIndirect,
				     uint32_t maxCountOrCount, const volatile void *countAddress, uint32_t strideInBytes,
				     uint64_t modifier)
{
	ARIEL_CALL_HOT("%p, %#x, %u, %u, %p, %u, %#llx", (void *)buf, dataOffsetInBytes, countIndirect, maxCountOrCount,
		       (const void *)countAddress, strideInBytes, (unsigned long long)modifier);
	return draw_indirect_multi(buf, false, dataOffsetInBytes, countIndirect, maxCountOrCount, countAddress,
				   strideInBytes, modifier);
}

uint32_t *sceAgcDcbDrawIndexIndirectMulti(struct agc_cb *buf, uint32_t dataOffsetInBytes, uint32_t countIndirect,
					  uint32_t maxCountOrCount, const volatile void *countAddress,
					  uint32_t strideInBytes, uint64_t modifier)
{
	ARIEL_CALL_HOT("%p, %#x, %u, %u, %p, %u, %#llx", (void *)buf, dataOffsetInBytes, countIndirect, maxCountOrCount,
		       (const void *)countAddress, strideInBytes, (unsigned long long)modifier);
	return draw_indirect_multi(buf, true, dataOffsetInBytes, countIndirect, maxCountOrCount, countAddress,
				   strideInBytes, modifier);
}

/*
 * sceAgcDcbDrawIndexMultiInstanced(buf, indexCount, indexAddress, objectIds, instanceCount, modifier).
 * Signature: AnyPS5 DcbDraw/src/DrawIndexed.cpp:85. The console (agcbuild_DcbDrawIndexMultiInstanced_
 * a-c), 15 dwords: the frame with tag 0xc6000006, opcode 0x3a (header 0xc0073a00), the count, the
 * index address, the instance count or 1 when it is 0 (row c), the object-id address, the instance
 * count as it is, and 0x80 | NOT_EOP (from the modifier's bit 8). Mesa knows 0x3a only as
 * GFX6's MPEG_INDEX: whether gfx1013's CP takes this packet is not known (a board test, when the
 * submission takes it).
 */
uint32_t *sceAgcDcbDrawIndexMultiInstanced(struct agc_cb *buf, uint32_t indexCount, const volatile void *indexAddress,
					   const volatile void *objectIds, uint32_t instanceCount, uint64_t modifier)
{
	ARIEL_CALL_HOT("%p, %u, %p, %p, %u, %#llx", (void *)buf, indexCount, (const void *)indexAddress,
		       (const void *)objectIds, instanceCount, (unsigned long long)modifier);
	uint64_t g = (uint64_t)(uintptr_t)indexAddress, o = (uint64_t)(uintptr_t)objectIds;
	uint32_t *p = cb_alloc(buf, 15, __func__);
	p[0] = 0xc0017904u;
	p[1] = 0x342u;
	p[2] = 0xc6000006u;
	p[3] = PM4_PKT3(PM4_OP_DRAW_INDEX_MULTI_INST_AGC, 7);
	p[4] = indexCount;
	p[5] = (uint32_t)g;
	p[6] = (uint32_t)(g >> 32);
	p[7] = instanceCount ? instanceCount : 1u;
	p[8] = (uint32_t)o;
	p[9] = (uint32_t)(o >> 32);
	p[10] = instanceCount;
	p[11] = 0x80u | draw_initiator(modifier, true);
	p[12] = 0xc0017904u;
	p[13] = 0x342u;
	p[14] = 0xc6000000u;
	return p;
}

/*
 * sceAgcDcbDrawIndexOffset(buf, indexOffset, indexCount, modifier): DRAW_INDEX_OFFSET_2, a draw from
 * the index buffer set with sceAgcDcbSetIndexBuffer. Signature: AnyPS5 DcbDraw/src/DrawIndexed.cpp:30.
 * The console (agcbuild_DcbDrawIndexOffset_a-c): 0xc0033500, the count (max_size), the offset, the
 * count, the initiator. A count of 0 gives max_size 1 in AnyPS5 (no row: level 2).
 */
uint32_t *sceAgcDcbDrawIndexOffset(struct agc_cb *buf, uint32_t indexOffset, uint32_t indexCount, uint64_t modifier)
{
	ARIEL_CALL_HOT("%p, %u, %u, %#llx", (void *)buf, indexOffset, indexCount, (unsigned long long)modifier);
	uint32_t *p = pkt(buf, PM4_OP_DRAW_INDEX_OFFSET_2_AGC, 4, __func__);
	p[1] = indexCount ? indexCount : 1u;
	p[2] = indexOffset;
	p[3] = indexCount;
	p[4] = draw_initiator(modifier, true);
	return p;
}

/*
 * sceAgcDcbJump(buf, mode, cachePolicy, target, sizeInDwords): INDIRECT_BUFFER to another command
 * buffer. Signature: AnyPS5 DcbFlow/src/Control.cpp:31. The console (agcbuild_DcbJump_a-c): 0xc0023f00,
 * the target with its low two bits cleared, its high half, and IB_SIZE (20 bits, masked)
 * | CHAIN (bit 20) from mode bit 0 | CACHE_POLICY (bits 28-29) | 0x0f200000 always (bit 21
 * and bits 24-27, PRE_ENA and VMID in mesa's GFX11 header S_3F3_*). Ariel writes the console's words.
 * Mesa chains with VALID (bit 23) and no VMID (radv_amdgpu_cs.c). The packet does not reach the GPU:
 * the submission follows the jump on the CPU (agc_submit.c, sdk/PROPOSAL-dcb-jump.md 1B), so which
 * form gfx1013's CP takes under Linux is not measured (a board probe, the proposal's 1A).
 */
uint32_t *sceAgcDcbJump(struct agc_cb *buf, uint8_t mode, uint8_t cachePolicy, const uint32_t *target,
			uint32_t sizeInDwords)
{
	ARIEL_CALL_HOT("%p, %u, %u, %p, %u", (void *)buf, mode, cachePolicy, (const void *)target, sizeInDwords);
	uint64_t t = (uint64_t)(uintptr_t)target;
	uint32_t *p = pkt(buf, PM4_OP_INDIRECT_BUFFER_AGC, 3, __func__);
	p[1] = (uint32_t)t & ~3u;
	p[2] = (uint32_t)(t >> 32);
	p[3] = 0x0f200000u | (uint32_t)(cachePolicy & 3u) << 28 | (uint32_t)(mode & 1u) << 20 | (sizeInDwords & 0xfffffu);
	return p;
}

/*
 * sceAgcDcbSetBaseIndirectArgs(buf, shaderType, indirectBaseAddr): SET_BASE, base index 1 (mesa
 * S_111_BASE_INDEX; RADV's base for indirect draw and dispatch arguments), header bit 1 (SHADER_TYPE)
 * for the dispatch base. Signature: AnyPS5 DcbDraw/src/Instancing.cpp:19. The console
 * (agcbuild_DcbSetBaseIndirectArgs_a-c): 0xc0021100 | shaderType << 1, then 1, the address with its
 * low three bits cleared, its high half whole. For a type past 1 the console ORed it into the
 * header (rows a, c), a broken packet: Ariel stops there.
 */
uint32_t *sceAgcDcbSetBaseIndirectArgs(struct agc_cb *buf, uint32_t shaderType, const volatile void *indirectBaseAddr)
{
	ARIEL_CALL_HOT("%p, %u, %p", (void *)buf, shaderType, (const void *)indirectBaseAddr);
	if (shaderType > 1u)
		cb_stop(__func__, "a shader type past 1 (the console writes it into the header)", NULL);
	uint64_t a = (uint64_t)(uintptr_t)indirectBaseAddr;
	uint32_t *p = pkt(buf, PM4_OP_SET_BASE_AGC, 3, __func__);
	p[0] |= shaderType << 1;
	p[1] = 1;
	p[2] = (uint32_t)a & ~7u;
	p[3] = (uint32_t)(a >> 32);
	return p;
}

/*
 * sceAgcDcbSetIndexBuffer(buf, indexAddress): INDEX_BASE. Signature: AnyPS5 DcbDraw/src/IndexBuffer.cpp:11.
 * The console (agcbuild_DcbSetIndexBuffer_a-c): 0xc0012600, the address with bit 0 cleared,
 * its high half. sceAgcDcbSetIndexCount(buf, indexCount): INDEX_BUFFER_SIZE (IndexBuffer.cpp:20);
 * the console (agcbuild_DcbSetIndexCount_a-c): 0xc0001300 and the count as it is.
 */
uint32_t *sceAgcDcbSetIndexBuffer(struct agc_cb *buf, uint64_t indexAddress)
{
	ARIEL_CALL_HOT("%p, %#llx", (void *)buf, (unsigned long long)indexAddress);
	uint32_t *p = pkt(buf, PM4_OP_INDEX_BASE_AGC, 2, __func__);
	p[1] = (uint32_t)indexAddress & ~1u;
	p[2] = (uint32_t)(indexAddress >> 32);
	return p;
}

uint32_t *sceAgcDcbSetIndexCount(struct agc_cb *buf, uint32_t indexCount)
{
	ARIEL_CALL_HOT("%p, %u", (void *)buf, indexCount);
	uint32_t *p = pkt(buf, PM4_OP_INDEX_BUFFER_SIZE_AGC, 1, __func__);
	p[1] = indexCount;
	return p;
}

/*
 * sceAgcDcbSetPredication(buf, condition, op, waitOp, address, countInDwords): SET_PREDICATION.
 * Signature: AnyPS5 DcbState/src/Predication.cpp:12 (countInDwords unused there). The console
 * (agcbuild_DcbSetPredication_a-c): 0xc0022000, then PRED_BOOL bit 8 (condition & 1), HINT bit 12
 * (waitOp & 1), PRED_OP bits 16-18 (op & 7) (mesa S_201_*), the address with its low four bits
 * cleared, its high half. countInDwords is a stack argument no row covers: not written, as AnyPS5.
 */
uint32_t *sceAgcDcbSetPredication(struct agc_cb *buf, uint8_t condition, uint8_t op, uint8_t waitOp,
				  const volatile void *address, uint32_t countInDwords)
{
	ARIEL_CALL_HOT("%p, %u, %u, %u, %p, %u", (void *)buf, condition, op, waitOp, (const void *)address,
		       countInDwords);
	uint64_t a = (uint64_t)(uintptr_t)address;
	uint32_t *p = pkt(buf, PM4_OP_SET_PREDICATION_AGC, 3, __func__);
	p[1] = (uint32_t)(condition & 1u) << 8 | (uint32_t)(waitOp & 1u) << 12 |
	       (uint32_t)(op & 7u) << (PKT_MUT(18) ? 17 : 16);
	p[2] = (uint32_t)a & ~0xfu;
	p[3] = (uint32_t)(a >> 32);
	return p;
}

/*
 * sceAgcDcbStallCommandBufferParser(buf): PFP_SYNC_ME, the prefetch parser waits for the micro engine.
 * Signature: AnyPS5 DcbFlow/src/Sync.cpp:47. The console (agcbuild_DcbStallCommandBufferParser_a-c):
 * 0xc0004200 0, the packet mesa writes (ac_cmdbuf.c, PKT3_PFP_SYNC_ME with a 0 body).
 */
uint32_t *sceAgcDcbStallCommandBufferParser(struct agc_cb *buf)
{
	ARIEL_CALL_HOT("%p", (void *)buf);
	uint32_t *p = pkt(buf, PM4_OP_PFP_SYNC_ME, 1, __func__);
	p[1] = 0;
	return p;
}

/*
 * sceAgcSet{Cx,Sh,Uc}RegIndirectPatch{AddRegisters,SetAddress}(cmd, ...): change a LOAD_*_REG_INDEX
 * written by sceAgcDcbSet*RegistersIndirect: add to its pair count (dw4), or set its array's address
 * (dw1-2). Signatures: AnyPS5 Patch/src/IndirectRegisters.cpp:12-47 (Command/src/Packet.cpp:160-172).
 * No console words. Ariel checks the packet is the one its writer wrote (header, dw3 0x80000000) and
 * writes the address as the writer does (low two bits cleared); a count past 14 bits stops.
 */
static uint32_t *indirect_packet(uint32_t *cmd, uint32_t opcode, const char *fn)
{
	if (!cmd || ((uintptr_t)cmd & 3u) || cmd[0] != PM4_PKT3(opcode, 3) || cmd[3] != LOAD_REG_INDEX_OFFSET_AND_DATA ||
	    cmd[4] > 0x3fffu)
		cb_stop(fn, "not the LOAD_*_REG_INDEX packet sceAgcDcbSet*RegistersIndirect writes", NULL);
	return cmd;
}

static int indirect_add(uint32_t *cmd, uint32_t opcode, uint32_t numRegs, const char *fn)
{
	indirect_packet(cmd, opcode, fn);
	if (numRegs > 0x3fffu - cmd[4])
		cb_stop(fn, "a pair count past 14 bits", NULL);
	cmd[4] += numRegs;
	return 0;
}

static int indirect_address(uint32_t *cmd, uint32_t opcode, const volatile void *regs, const char *fn)
{
	indirect_packet(cmd, opcode, fn);
	uint64_t a = (uint64_t)(uintptr_t)regs;
	cmd[1] = (uint32_t)a & ~3u;
	cmd[2] = (uint32_t)(a >> 32);
	return 0;
}

int sceAgcSetCxRegIndirectPatchAddRegisters(uint32_t *cmd, uint32_t numRegs)
{
	ARIEL_CALL_HOT("%p, %u", (void *)cmd, numRegs);
	return indirect_add(cmd, PM4_OP_LOAD_CONTEXT_REG_INDEX, numRegs, __func__);
}

int sceAgcSetShRegIndirectPatchAddRegisters(uint32_t *cmd, uint32_t numRegs)
{
	ARIEL_CALL_HOT("%p, %u", (void *)cmd, numRegs);
	return indirect_add(cmd, PM4_OP_LOAD_SH_REG_INDEX, numRegs, __func__);
}

int sceAgcSetUcRegIndirectPatchAddRegisters(uint32_t *cmd, uint32_t numRegs)
{
	ARIEL_CALL_HOT("%p, %u", (void *)cmd, numRegs);
	return indirect_add(cmd, PM4_OP_LOAD_UCONFIG_REG_INDEX, numRegs, __func__);
}

int sceAgcSetCxRegIndirectPatchSetAddress(uint32_t *cmd, const volatile struct agc_reg_pair *regs)
{
	ARIEL_CALL_HOT("%p, %p", (void *)cmd, (const void *)regs);
	return indirect_address(cmd, PM4_OP_LOAD_CONTEXT_REG_INDEX, regs, __func__);
}

int sceAgcSetShRegIndirectPatchSetAddress(uint32_t *cmd, const volatile struct agc_reg_pair *regs)
{
	ARIEL_CALL_HOT("%p, %p", (void *)cmd, (const void *)regs);
	return indirect_address(cmd, PM4_OP_LOAD_SH_REG_INDEX, regs, __func__);
}

int sceAgcSetUcRegIndirectPatchSetAddress(uint32_t *cmd, const volatile struct agc_reg_pair *regs)
{
	ARIEL_CALL_HOT("%p, %p", (void *)cmd, (const void *)regs);
	return indirect_address(cmd, PM4_OP_LOAD_UCONFIG_REG_INDEX, regs, __func__);
}

/*
 * Lot 12d-3, the patches title A and C's eboot.bin import (research/libSceAgc-spec/lots-12c-12d.md, "Lot 12d-3").
 * Signatures and checks: AnyPS5 6c1efc7 Patch/src/{IndirectRegisters,Jump,Branch}.cpp and
 * Predication/src/Predication.cpp (no stated source; its note gives the branch signature from a
 * title's calls). No console rows. The callers (disassembled, level 2): A +0x3a7b90 and C +0x68880d0
 * jump to JumpPatchSetTarget_0300 as they are; A +0x3a7ba0 and C +0x68880e0 turn (cmd, target, size)
 * into (cmd, 0, target, size) first, the plain form with cache policy 0; C +0x68880c0 does the same
 * for BranchPatchSetThenTarget_0300, +0x68880c7 for the _0300 form itself. Each patch checks the
 * packet is the one its writer wrote (the whole header) and stops on anything else: AnyPS5 throws
 * there, and what a console does is unknown.
 *
 * sceAgcSetCxRegIndirectPatchSetNumRegisters(cmd, n): the pair count (dw4) of a LOAD_CONTEXT_REG_INDEX
 * from sceAgcDcbSetCxRegistersIndirect set to n; n past 14 bits stops.
 */
int sceAgcSetCxRegIndirectPatchSetNumRegisters(uint32_t *cmd, uint32_t numRegs)
{
	ARIEL_CALL_HOT("%p, %u", (void *)cmd, numRegs);
	indirect_packet(cmd, PM4_OP_LOAD_CONTEXT_REG_INDEX, __func__);
	if (numRegs > 0x3fffu)
		cb_stop(__func__, "a pair count past 14 bits", NULL);
	cmd[4] = numRegs;
	return 0;
}

/* the target words both patches write: the address, its high half, and IB_SIZE [19:0] with
 * CACHE_POLICY [29:28] (mesa's GFX11 table, as sceAgcDcbJump / sceAgcCbBranch write them); the other
 * bits of the size word are the writer's. A null or unaligned target, a size past 20 bits or a cache
 * policy past 3 stop (AnyPS5 refuses them; no console row). */
static void patch_target(uint32_t *w, uint8_t cachePolicy, const volatile uint32_t *target, uint32_t size,
			 const char *fn)
{
	uint64_t t = (uint64_t)(uintptr_t)target;
	if (!target || (t & 3u) || size > 0xfffffu || cachePolicy > 3u)
		cb_stop(fn, "a target no source covers (null or unaligned, size past 20 bits, or cache policy past 3)",
			NULL);
	w[0] = (uint32_t)t;
	w[1] = (uint32_t)(t >> 32);
	w[2] = (w[2] & ~(0xfffffu | 3u << 28)) | size | (uint32_t)cachePolicy << 28;
}

/* sceAgcJumpPatchSetTarget_0300(cmd, cachePolicy, target, size): the INDIRECT_BUFFER of
 * sceAgcDcbJump (header 0xc0023f00); dw1-3. The policy is read as one byte, as the branch's (AnyPS5
 * types it 64-bit here; the callers' wrappers hand a 32-bit 0 or pass on what they got). */
int sceAgcJumpPatchSetTarget_0300(uint32_t *cmd, uint8_t cachePolicy, const volatile uint32_t *target,
				  uint32_t sizeInDwords)
{
	ARIEL_CALL_HOT("%p, %u, %p, %u", (void *)cmd, cachePolicy, (const void *)target, sizeInDwords);
	if (!cmd || ((uintptr_t)cmd & 3u) || cmd[0] != PM4_PKT3(PM4_OP_INDIRECT_BUFFER_AGC, 2))
		cb_stop(__func__, "not the INDIRECT_BUFFER sceAgcDcbJump writes", NULL);
	patch_target(cmd + 1, cachePolicy, target, sizeInDwords, __func__);
	return 0;
}

/* sceAgcBranchPatchSetThenTarget_0300(cmd, cachePolicy, target, size): buffer 1 of the
 * COND_INDIRECT_BUFFER of sceAgcCbBranch (header 0xc00c3f00); dw8-10. */
int sceAgcBranchPatchSetThenTarget_0300(uint32_t *cmd, uint8_t cachePolicy, const volatile uint32_t *target,
					uint32_t sizeInDwords)
{
	ARIEL_CALL_HOT("%p, %u, %p, %u", (void *)cmd, cachePolicy, (const void *)target, sizeInDwords);
	if (!cmd || ((uintptr_t)cmd & 3u) || cmd[0] != PM4_PKT3(PM4_OP_INDIRECT_BUFFER_AGC, 12))
		cb_stop(__func__, "not the COND_INDIRECT_BUFFER sceAgcCbBranch writes", NULL);
	patch_target(cmd + 8, cachePolicy, target, sizeInDwords, __func__);
	return 0;
}

/*
 * Lot 12f, four patches title D imports (research/libSceAgc-spec/lots-12c-12d.md, "Lot 12f"). Fields:
 * AnyPS5 6c1efc7 Patch/src/{Branch,IndirectRegisters}.cpp and title D's stand-in libSceAgc (read
 * only, disassembled; level 4), which agree on every word written. On a packet that is not the
 * writer's, the stand-in answers 0x8a6c000c and writes nothing, AnyPS5 throws: Ariel stops, as the
 * siblings above (the console's answer is not known).
 *
 * sceAgcBranchPatchSetElseTarget_0300(cmd, cachePolicy, target, size): buffer 2 of sceAgcCbBranch's
 * packet, dw11-13 (the stand-in: dw11 address & ~3, dw12 its high half, dw13 size [19:0] | policy
 * [29:28], the other bits kept).
 */
int sceAgcBranchPatchSetElseTarget_0300(uint32_t *cmd, uint8_t cachePolicy, const volatile uint32_t *target,
					uint32_t sizeInDwords)
{
	ARIEL_CALL_HOT("%p, %u, %p, %u", (void *)cmd, cachePolicy, (const void *)target, sizeInDwords);
	if (!cmd || ((uintptr_t)cmd & 3u) || cmd[0] != PM4_PKT3(PM4_OP_INDIRECT_BUFFER_AGC, 12))
		cb_stop(__func__, "not the COND_INDIRECT_BUFFER sceAgcCbBranch writes", NULL);
	patch_target(cmd + 11, cachePolicy, target, sizeInDwords, __func__);
	return 0;
}

/* sceAgcBranchPatchSetCompareAddress(cmd, compareAddress): dw2-3 of sceAgcCbBranch's packet, the
 * address with its low three bits cleared as the writer does (the console's row agcbuild_CbBranch_a;
 * the stand-in keeps dw2[2:0] and refuses no address). AnyPS5 refuses an address not 8-byte
 * aligned; the console's writer takes one, so Ariel takes it here too. */
int sceAgcBranchPatchSetCompareAddress(uint32_t *cmd, const volatile uint64_t *compareAddress)
{
	ARIEL_CALL_HOT("%p, %p", (void *)cmd, (const void *)compareAddress);
	if (!cmd || ((uintptr_t)cmd & 3u) || cmd[0] != PM4_PKT3(PM4_OP_INDIRECT_BUFFER_AGC, 12))
		cb_stop(__func__, "not the COND_INDIRECT_BUFFER sceAgcCbBranch writes", NULL);
	uint64_t a = (uint64_t)(uintptr_t)compareAddress;
	cmd[2] = (cmd[2] & 7u) | ((uint32_t)a & ~7u);
	cmd[3] = (uint32_t)(a >> 32);
	return 0;
}

/* sceAgcSet{Sh,Uc}RegIndirectPatchSetNumRegisters(cmd, n): the Cx form's rule for LOAD_SH_REG_INDEX
 * and LOAD_UCONFIG_REG_INDEX (the stand-in: the same code with opcode 0x63 / 0x64). */
static int indirect_set_count(uint32_t *cmd, uint32_t opcode, uint32_t numRegs, const char *fn)
{
	indirect_packet(cmd, opcode, fn);
	if (numRegs > 0x3fffu)
		cb_stop(fn, "a pair count past 14 bits", NULL);
	cmd[4] = numRegs;
	return 0;
}

int sceAgcSetShRegIndirectPatchSetNumRegisters(uint32_t *cmd, uint32_t numRegs)
{
	ARIEL_CALL_HOT("%p, %u", (void *)cmd, numRegs);
	return indirect_set_count(cmd, PM4_OP_LOAD_SH_REG_INDEX, numRegs, __func__);
}

int sceAgcSetUcRegIndirectPatchSetNumRegisters(uint32_t *cmd, uint32_t numRegs)
{
	ARIEL_CALL_HOT("%p, %u", (void *)cmd, numRegs);
	return indirect_set_count(cmd, PM4_OP_LOAD_UCONFIG_REG_INDEX, numRegs, __func__);
}

/*
 * Lot 12g, seven patches title D imports whose writers Ariel has (research/libSceAgc-spec/
 * lots-12c-12d.md, "Lot 12g"). Fields: AnyPS5 6c1efc7 Patch/src/{CondExec,Rewind,Dma}.cpp and title
 * D's stand-in libSceAgc (read only, disassembled; level 4), which agree on every word written. The
 * stand-in checks only the opcode byte, answers 0x8a6c000c on another packet and masks a value out of
 * range where AnyPS5 throws; the console's answer is not known, so Ariel stops by name, as lot 12f.
 *
 * sceAgc{,Async}CondExecPatchSetCommandAddress(cmd, command): dw1-2 of the COND_EXEC that
 * sceAgcDcbCondExec / sceAgcAcbCondExec write (both 0xc0032200), dw1's low two bits kept as both
 * sources do. Neither the writer (the console's row agcbuild_DcbCondExec_a clears the low two
 * bits) nor the stand-in refuses an address, so Ariel takes any, as the 12f compare patch
 * (AnyPS5 refuses a null or unaligned one).
 */
static void cond_exec_packet(const uint32_t *cmd, const char *fn)
{
	if (!cmd || ((uintptr_t)cmd & 3u) || cmd[0] != PM4_PKT3(PM4_OP_COND_EXEC_AGC, 3))
		cb_stop(fn, "not the COND_EXEC sceAgcDcbCondExec / sceAgcAcbCondExec write", NULL);
}

static int cond_exec_set_address(uint32_t *cmd, const volatile uint32_t *command, const char *fn)
{
	cond_exec_packet(cmd, fn);
	uint64_t a = (uint64_t)(uintptr_t)command;
	cmd[1] = (cmd[1] & 3u) | ((uint32_t)a & ~3u);
	cmd[2] = (uint32_t)(a >> 32);
	return 0;
}

/* sceAgc{,Async}CondExecPatchSetEnd(cmd, buffer): dw4 EXEC_COUNT [13:0], the dwords from the packet's
 * end (cmd + 5) to buffer; dw4's other bits kept (both sources). The stand-in takes the 32-bit byte
 * difference, divides by 4 and masks to 14 bits; AnyPS5 refuses a null or unaligned end and a count
 * past 0x3fff. Ariel stops on an end before the packet's end, an unaligned one, or a count past 14
 * bits: a masked count would skip the wrong dwords on the GPU. */
static int cond_exec_set_end(uint32_t *cmd, const volatile uint32_t *buffer, const char *fn)
{
	cond_exec_packet(cmd, fn);
	uintptr_t end = (uintptr_t)buffer, from = (uintptr_t)(cmd + 5);
	if (end < from || (end & 3u) || (end - from) / 4u > 0x3fffu)
		cb_stop(fn, "an end before the packet's end, unaligned, or past 14 bits of dwords", NULL);
	cmd[4] = (cmd[4] & ~0x3fffu) | (uint32_t)((end - from) / 4u);
	return 0;
}

int sceAgcCondExecPatchSetCommandAddress(uint32_t *cmd, const volatile uint32_t *command)
{
	ARIEL_CALL_HOT("%p, %p", (void *)cmd, (const void *)command);
	return cond_exec_set_address(cmd, command, __func__);
}

int sceAgcCondExecPatchSetEnd(uint32_t *cmd, const volatile uint32_t *buffer)
{
	ARIEL_CALL_HOT("%p, %p", (void *)cmd, (const void *)buffer);
	return cond_exec_set_end(cmd, buffer, __func__);
}

int sceAgcAsyncCondExecPatchSetCommandAddress(uint32_t *cmd, const volatile uint32_t *command)
{
	ARIEL_CALL_HOT("%p, %p", (void *)cmd, (const void *)command);
	return cond_exec_set_address(cmd, command, __func__);
}

int sceAgcAsyncCondExecPatchSetEnd(uint32_t *cmd, const volatile uint32_t *buffer)
{
	ARIEL_CALL_HOT("%p, %p", (void *)cmd, (const void *)buffer);
	return cond_exec_set_end(cmd, buffer, __func__);
}

/* sceAgc{,Async}RewindPatchSetRewindState(cmd, state): dw1 VALID [31] of the REWIND that
 * sceAgcDcbRewind / sceAgcAcbRewind write (0xc0005900), the CP's prefetch held at it until the bit is
 * set. The stand-in keeps dw1[30:0] and takes bit 0 of the byte; AnyPS5 stores state << 31 with
 * release order and refuses a state past 1. On the writer's packet (dw1[30:0] 0) both give the same
 * word. Ariel keeps dw1[30:0], stores with release order (the CPU's earlier writes to the held
 * buffer are seen first), and stops on a state past 1. */
static int rewind_set_state(uint32_t *cmd, uint8_t state, const char *fn)
{
	if (!cmd || ((uintptr_t)cmd & 3u) || cmd[0] != PM4_PKT3(PM4_OP_REWIND_AGC, 0))
		cb_stop(fn, "not the REWIND sceAgcDcbRewind / sceAgcAcbRewind write", NULL);
	if (state > 1u)
		cb_stop(fn, "a rewind state past 1", NULL);
	__atomic_store_n(&cmd[1], (cmd[1] & 0x7fffffffu) | (uint32_t)state << 31, __ATOMIC_RELEASE);
	return 0;
}

int sceAgcRewindPatchSetRewindState(uint32_t *cmd, uint8_t state)
{
	ARIEL_CALL_HOT("%p, %u", (void *)cmd, state);
	return rewind_set_state(cmd, state, __func__);
}

int sceAgcAsyncRewindPatchSetRewindState(uint32_t *cmd, uint8_t state)
{
	ARIEL_CALL_HOT("%p, %u", (void *)cmd, state);
	return rewind_set_state(cmd, state, __func__);
}

/* sceAgcDmaDataPatchSetSrcAddressOrOffsetOrImmediate(cmd, address): dw2-3 of a DMA_DATA, the source
 * (AnyPS5 Patch/src/Dma.cpp:19; the stand-in writes the same quadword at cmd + 8 and checks the
 * opcode byte 0x50). The header must be the one dma_data writes, as the Dst sibling. */
int sceAgcDmaDataPatchSetSrcAddressOrOffsetOrImmediate(uint32_t *cmd, uint64_t address)
{
	ARIEL_CALL_HOT("%p, %#llx", (void *)cmd, (unsigned long long)address);
	if (!cmd || ((uintptr_t)cmd & 3u) || cmd[0] != PM4_PKT3(PM4_OP_DMA_DATA_AGC, 5))
		cb_stop(__func__, "not a DMA_DATA packet", NULL);
	cmd[2] = (uint32_t)address;
	cmd[3] = (uint32_t)(address >> 32);
	return 0;
}

/*
 * Lot 12h, ten patches and one writer title D imports (research/libSceAgc-spec/lots-12c-12d.md, "Lot
 * 12h"). Patch fields: AnyPS5 6c1efc7 Patch/src/WaitRegMem.cpp:25-97 and QueueEndOfPipeAction.cpp:33-58,
 * and title D's stand-in libSceAgc (read only, disassembled; level 4, module +0xd1b0..0xd58f). The
 * stand-in checks only the opcode byte (0x37, 0x49; 0x79 then 0x3c / 0x93 for the wait), answers
 * 0x8a6c000c on another packet and masks a value out of range where AnyPS5 throws; as lots 12f and
 * 12g, Ariel checks the whole header its writer wrote and stops by name. Where the two sources write
 * different words, or a word Ariel's writer would not write, the patch stops too, so a patched packet
 * is always one Ariel's writer could have written.
 */

/* WRITE_DATA as write_data writes it: type 3, opcode 0x37, header bits 0-7 clear, COUNT numDwords + 2
 * with numDwords 1..0x3ffd */
static void write_data_packet(const uint32_t *cmd, const char *fn)
{
	if (!cmd || ((uintptr_t)cmd & 3u) || (cmd[0] & 0xc000ffffu) != (0xc0000000u | PM4_OP_WRITE_DATA_AGC << 8) ||
	    ((cmd[0] >> 16) & 0x3fffu) < 3u)
		cb_stop(fn, "not the WRITE_DATA sceAgcDcbWriteData / sceAgcAcbWriteData write", NULL);
}

/* sceAgcAsyncWriteDataPatchSetAddressOrOffset(cmd, address): dw2-3, as the Dcb form above (AnyPS5
 * WaitRegMem.cpp:79, the same code as :75; the stand-in +0xd510, the same quadword store as its Dcb
 * form +0xd480). An unaligned address stops as in the writer. */
int sceAgcAsyncWriteDataPatchSetAddressOrOffset(uint32_t *cmd, uint64_t address)
{
	ARIEL_CALL_HOT("%p, %#llx", (void *)cmd, (unsigned long long)address);
	write_data_packet(cmd, __func__);
	if (address & 3u)
		cb_stop(__func__, "an unaligned address", NULL);
	cmd[2] = (uint32_t)address;
	cmd[3] = (uint32_t)(address >> 32);
	return 0;
}

/* sceAgcWriteDataPatchSetDst(cmd, dst): dw1 ENGINE_SEL bit 30 = dst bit 0, DST_SEL [11:8] = dst bits
 * 1-4, as sceAgcDcbWriteData maps them (AnyPS5 WaitRegMem.cpp:25-33; the stand-in +0xd4d0 the same
 * bits, and it also clears bit 31, which AnyPS5 keeps and Ariel's writer never sets: a dw1 with bit 31
 * set stops). Ariel takes the destinations its writer takes (DST_SEL 2 or 5); others stop, a dst past 5
 * bits too (AnyPS5 throws, the stand-in masks). */
int sceAgcWriteDataPatchSetDst(uint32_t *cmd, uint8_t dst)
{
	ARIEL_CALL_HOT("%p, %#x", (void *)cmd, dst);
	write_data_packet(cmd, __func__);
	if (dst > 0x1fu || (((dst >> 1) & 0xfu) != 2u && ((dst >> 1) & 0xfu) != 5u))
		cb_stop(__func__, "a destination the writer does not take (DST_SEL 2 or 5, 5 bits)", NULL);
	if (cmd[1] & 0x80000000u)
		cb_stop(__func__, "dw1 bit 31 set: not a WRITE_DATA sceAgcDcbWriteData writes", NULL);
	cmd[1] = (cmd[1] & ~0x40000f00u) | (uint32_t)(dst & 1u) << 30 | (uint32_t)(dst & 0x1eu) << 7;
	return 0;
}

/* sceAgcAsyncWriteDataPatchSetDst(cmd, dst): dw1 DST_SEL [11:8] = dst, no engine bit, as
 * sceAgcAcbWriteData (AnyPS5 WaitRegMem.cpp:25-33 with compute; the stand-in +0xd560). DST_SEL 2 or 5
 * only, as the writer. */
int sceAgcAsyncWriteDataPatchSetDst(uint32_t *cmd, uint8_t dst)
{
	ARIEL_CALL_HOT("%p, %#x", (void *)cmd, dst);
	write_data_packet(cmd, __func__);
	if (dst != 2u && dst != 5u)
		cb_stop(__func__, "a destination the writer does not take (DST_SEL 2 or 5)", NULL);
	cmd[1] = (cmd[1] & ~0xf00u) | (uint32_t)dst << 8;
	return 0;
}

/* sceAgc{,Async}WriteDataPatchSetCachePolicy(cmd, cachePolicy): dw1 CACHE_POLICY [26:25] (AnyPS5
 * WaitRegMem.cpp:35-40; the stand-in +0xd4a0 and +0xd530, the same code). A policy past 3 stops. */
static int write_data_set_policy(uint32_t *cmd, uint8_t cachePolicy, const char *fn)
{
	write_data_packet(cmd, fn);
	if (cachePolicy > 3u)
		cb_stop(fn, "a cache policy past 3", NULL);
	cmd[1] = (cmd[1] & ~(3u << 25)) | (uint32_t)cachePolicy << 25;
	return 0;
}

int sceAgcWriteDataPatchSetCachePolicy(uint32_t *cmd, uint8_t cachePolicy)
{
	ARIEL_CALL_HOT("%p, %u", (void *)cmd, cachePolicy);
	return write_data_set_policy(cmd, cachePolicy, __func__);
}

int sceAgcAsyncWriteDataPatchSetCachePolicy(uint32_t *cmd, uint8_t cachePolicy)
{
	ARIEL_CALL_HOT("%p, %u", (void *)cmd, cachePolicy);
	return write_data_set_policy(cmd, cachePolicy, __func__);
}

/* sceAgcWaitRegMemPatchReference(cmd, reference): the wait's dw4, the reference's low half; on the
 * 64-bit wait the high half (dw5) is kept (AnyPS5 WaitRegMem.cpp:57; the stand-in +0xd230 stores the
 * 32-bit argument at wait + 0x10). The whole frame is checked, as the address patch. */
int sceAgcWaitRegMemPatchReference(uint32_t *cmd, uint32_t reference)
{
	ARIEL_CALL_HOT("%p, %#x", (void *)cmd, reference);
	uint32_t *w = wait_frame(cmd, __func__);
	w[4] = reference;
	return 0;
}

/* sceAgcWaitRegMemPatchCompareFunction(cmd, compareFunction): the wait's dw1 FUNCTION [2:0] (AnyPS5
 * WaitRegMem.cpp:69; the stand-in +0xd1b0). Both sources mask the byte to 3 bits; Ariel stops past 6,
 * as its writer does (7 is reserved, and a masked value would wait on another function). */
int sceAgcWaitRegMemPatchCompareFunction(uint32_t *cmd, uint8_t compareFunction)
{
	ARIEL_CALL_HOT("%p, %u", (void *)cmd, compareFunction);
	uint32_t *w = wait_frame(cmd, __func__);
	if (compareFunction > 6u)
		cb_stop(__func__, "a compare function past 6 (the writer's range)", NULL);
	w[1] = (w[1] & ~7u) | compareFunction;
	return 0;
}

/* the RELEASE_MEM sceAgcCbReleaseMem writes (0xc0064900), as the address patch above */
static void release_mem_packet(const uint32_t *cmd, const char *fn)
{
	if (!cmd || ((uintptr_t)cmd & 3u) || cmd[0] != PM4_PKT3(PM4_OP_RELEASE_MEM, 6))
		cb_stop(fn, "not the RELEASE_MEM sceAgcCbReleaseMem writes", NULL);
}

/* sceAgcQueueEndOfPipeActionPatchGcrCntl(cmd, gcrControl): dw1 GCR_CNTL [23:12] (AnyPS5
 * QueueEndOfPipeAction.cpp:41; the stand-in +0xd370, the other bits of dw1-2 kept). The sources write
 * different words for GL2_INV without GL2_WB ((gcr & 0x300) == 0x100): AnyPS5's patch adds GL2_WB
 * (0x200), as AnyPS5's writer (Cb/src/Sync.cpp:51) and the stand-in's writer (+0x2721) do; the
 * stand-in's patch writes the value as it is, as Ariel's writer does. That case stops, a value past 12
 * bits too (AnyPS5 throws, the stand-in masks). */
int sceAgcQueueEndOfPipeActionPatchGcrCntl(uint32_t *cmd, uint16_t gcrControl)
{
	ARIEL_CALL_HOT("%p, %#x", (void *)cmd, gcrControl);
	release_mem_packet(cmd, __func__);
	if (gcrControl > 0xfffu)
		cb_stop(__func__, "a GCR control past 12 bits", NULL);
	if ((gcrControl & 0x300u) == 0x100u)
		cb_stop(__func__, "GL2_INV without GL2_WB: the sources write different words", NULL);
	cmd[1] = (cmd[1] & ~0xfff000u) | (uint32_t)gcrControl << 12;
	return 0;
}

/* sceAgcQueueEndOfPipeActionPatchType(cmd, action): dw1 EVENT_TYPE [5:0] and EVENT_INDEX [11:8], 6 for
 * an action at or past 0x2f and 5 below (AnyPS5 QueueEndOfPipeAction.cpp:52; the stand-in +0xd3b0, both
 * clearing 0xf3f). Ariel's writer gives 6 only for CS_DONE 0x2f and PS_DONE 0x30 (mesa
 * ac_emit_cp_release_mem), where both sources' writers give 6 for every action from 0x2f: on 0x31-0x3f
 * the writers differ, so the patch stops there; past 0x3f too (AnyPS5 throws, the stand-in masks). */
int sceAgcQueueEndOfPipeActionPatchType(uint32_t *cmd, uint8_t action)
{
	ARIEL_CALL_HOT("%p, %#x", (void *)cmd, action);
	release_mem_packet(cmd, __func__);
	if (action > 0x30u)
		cb_stop(__func__, "an action past 0x30 (the writers differ on its event index, or past 6 bits)", NULL);
	cmd[1] = (cmd[1] & ~0xf3fu) | action | (action >= 0x2fu ? 6u : 5u) << 8;
	return 0;
}

/* sceAgcQueueEndOfPipeActionPatchData(cmd, data): dw5-6 (AnyPS5 QueueEndOfPipeAction.cpp:33; the
 * stand-in +0xd400 stores the quadword at cmd + 0x14). The stand-in writes nothing and answers 0 when
 * INT_SEL is 4 or DATA_SEL is 5 (GDS: dw5-6 hold the GDS offset and size), where AnyPS5 writes the
 * data; AnyPS5 throws on data past 32 bits with DATA_SEL 1, where the stand-in writes it. Those three
 * cases stop. */
int sceAgcQueueEndOfPipeActionPatchData(uint32_t *cmd, uint64_t data)
{
	ARIEL_CALL_HOT("%p, %#llx", (void *)cmd, (unsigned long long)data);
	release_mem_packet(cmd, __func__);
	uint32_t sel = cmd[2] >> 29, intsel = (cmd[2] >> 24) & 7u;
	if (sel == AGC_DATA_SEL_GDS || intsel == 4u)
		cb_stop(__func__, "a GDS or INT_SEL 4 release: the sources differ", NULL);
	if (sel == 1u && (data >> 32))
		cb_stop(__func__, "data past 32 bits for a 32-bit release", NULL);
	cmd[5] = (uint32_t)data;
	cmd[6] = (uint32_t)(data >> 32);
	return 0;
}

/*
 * sceAgcDcbSetIndexIndirectArgs(buf, attributeAddress, attributeIndex): INDEX_ATTRIBUTES_INDIRECT
 * (0x91, mesa packets/pm4_it_opcodes_gfx11.h; fields from packets/cp_pm4_table_data_gfx11.json:
 * dw1 indirect_mode [0], attribute_base_lo [31:4], dw2 attribute_base_hi, dw3 attribute_index [15:0]).
 * Signature: AnyPS5 DcbDraw/src/IndexBuffer.cpp:45. The console (agcbuild_DcbSetIndexIndirectArgs_a-c,
 * level 3): 0xc0029100, the address with its low four bits cleared (the rows show bits 0-1, bits
 * 2-3 are mesa's [31:4] and the stand-in's & 0xfffffff0), its high half, the index's low 16 bits;
 * nothing refused. The stand-in (+0x7320) writes the same words. Ariel writes the console's words
 * (AnyPS5 refuses an unaligned address and an index past 16 bits). Mesa has the packet only in its
 * GFX11 and GFX12 tables: whether gfx1013's CP takes it is not known (a board test, when the
 * submission takes it).
 */
#define PM4_OP_INDEX_ATTRIBUTES_INDIRECT_AGC 0x91u

uint32_t *sceAgcDcbSetIndexIndirectArgs(struct agc_cb *buf, uint64_t attributeAddress, uint32_t attributeIndex)
{
	ARIEL_CALL_HOT("%p, %#llx, %u", (void *)buf, (unsigned long long)attributeAddress, attributeIndex);
	uint32_t *p = pkt(buf, PM4_OP_INDEX_ATTRIBUTES_INDIRECT_AGC, 3, __func__);
	p[1] = (uint32_t)attributeAddress & ~0xfu;
	p[2] = (uint32_t)(attributeAddress >> 32);
	p[3] = attributeIndex & 0xffffu;
	return p;
}

/*
 * sceAgcSetPacketPredication(packet, predication): bit 0 of a type-3 header, PREDICATE (mesa sid.h
 * PKT3_PREDICATE): the CP runs the packet only when the last SET_PREDICATION passed. A predication
 * past 1, a null packet, a header that is not type 3 and the header-only NOP (0xffff1000, no length
 * to skip by) stop; AnyPS5 refuses the first three and sets the bit on the fourth.
 */
int sceAgcSetPacketPredication(uint32_t *packet, uint32_t predication)
{
	ARIEL_CALL_HOT("%p, %u", (void *)packet, predication);
	if (!packet || predication > 1u || packet[0] >> 30 != 3u || packet[0] == 0xffff1000u)
		cb_stop(__func__, "a predication past 1, a null packet, a header not of type 3, or the header-only NOP",
			NULL);
	packet[0] = (packet[0] & ~1u) | predication;
	return 0;
}

/*
 * sceAgcSetRangePredication(begin, end, predication): the packet predicate on every type-3 packet
 * of [begin, end), end excluded; answers 0. Title E (its executable) marks the packets of one draw
 * this way, then sets SET_PREDICATION (sceAgcDcbSetPredication). The walk, as two readings agree: a
 * dump's stand-in (title D's fakelib libSceAgc.sprx, export +0xcfc0, a static read of 2026-12-07)
 * and AnyPS5 (Predication.cpp:20, GPL, facts only): a header's bit 0 (PREDICATE) set to the
 * predication, the other bits kept; the next packet count + 2 dwords on (count = header bits 29:16,
 * mesa sid.h PKT_COUNT); the one-dword NOP (header & 0x3fffff00 == 0x3fff1000: NOP 0x10, count
 * 0x3fff, the type bits not read; the form sceAgcSetNop(1) writes) skipped by one dword and not
 * marked; an empty range changes nothing. Stops, where the two differ or neither knows the
 * console's answer: a predication past 1 (the stand-in clears the bit, AnyPS5 refuses), a null end
 * or begin, begin past end, a type-2 word (the stand-in walks it as a counted packet, AnyPS5 skips
 * one dword), a type-0 or type-1 header (the stand-in walks it, AnyPS5 refuses), and a packet that
 * runs past end (AnyPS5 refuses; the stand-in stops after it).
 */
int sceAgcSetRangePredication(uint32_t *begin, const volatile uint32_t *end, uint32_t predication)
{
	ARIEL_CALL_HOT("%p, %p, %u", (void *)begin, (const void *)end, predication);
	if (!begin || !end || (const volatile uint32_t *)begin > end || predication > 1u)
		cb_stop(__func__, "a null bound, begin past end, or a predication past 1", NULL);
	for (uint32_t *p = begin; p < (uint32_t *)(uintptr_t)end;) {
		uint32_t h = *p;
		if ((h & 0x3fffff00u) == 0x3fff1000u) {
#if AGC_RANGE_MUTATION == 1     /* control (make check): the one-dword NOP marked too */
			*p = (h & ~1u) | predication;
#endif
			p++;
			continue;
		}
		if (h >> 30 != 3u)
			cb_stop(__func__, "a word in the range that is not a type-3 header", NULL);
		uint64_t n = ((h >> 16) & 0x3fffu) + 2u;
		if (n > (uint64_t)((uint32_t *)(uintptr_t)end - p))
			cb_stop(__func__, "a packet that runs past the range's end", NULL);
		*p = (h & ~1u) | predication;
		p += n;
	}
	return 0;
}

/*
 * Class A, the Acb markers and flow writers (research/libSceAgc-spec/class-a.md, "Class A, step 1"). Titles
 * A and C import them; nothing supplied them. The console's words are prosper's oracle rows
 * agcbuild_Acb<name>_a-c (commit 3ea5cb9, level 3); field positions from mesa's GFX11 table for the
 * compute engine (packets/cp_pm4_table_data_gfx11.json, the "mec" packets), which every word a row
 * shows agrees with. Signatures: AnyPS5 5e58891 Acb/src/{Control,Dispatch,Sync}.cpp (GPL-2.0, read
 * only), each one's register arguments confirmed by the rows.
 */

/*
 * sceAgcAcbPushMarker(buf, str, color), sceAgcAcbPopMarker(buf). Pop (agcbuild_AcbPopMarker_a-c, the
 * same three dwords for any argument): the Dcb form's words with header 0xc0017900, no
 * RESET_FILTER_CAM bit. Push: no row; the Dcb form's NOP with the text (a deviation of debug data
 * only, as there).
 */
uint32_t *sceAgcAcbPushMarker(struct agc_cb *buf, const char *str, uint32_t color)
{
	ARIEL_CALL_HOT("%p, \"%s\", %#x", (void *)buf, str ? str : "(null)", color);
	return marker_text(buf, str, marker_len(str, __func__), __func__);
}

uint32_t *sceAgcAcbPopMarker(struct agc_cb *buf)
{
	ARIEL_CALL_HOT("%p", (void *)buf);
	return marker_pop(buf, 0xc0017900u, __func__);
}

/*
 * sceAgcAcbPushMarkerSpan(buf, str, length, color): the push with a text of `length` bytes, not
 * NUL-terminated (AnyPS5 Acb/src/Control.cpp:134, level 2; no row). sceAgcAcbSetMarker(buf, str,
 * color) and sceAgcAcbSetMarkerSpan(buf, str, length, color): a marker with no extent, the push then
 * the pop, the push's packet returned (AnyPS5 :139, :150, level 2; no row). What a console writes
 * for these three is not known: debug data, inert on the GPU, the same deviation as the push.
 * Stops: a null text with a length, a length of 0xfff0 or more (the push's limit).
 */
static uint32_t *marker_span(struct agc_cb *buf, const char *str, uint32_t length, const char *fn)
{
	if ((!str && length) || length >= AGC_MARKER_TEXT_MAX)
		cb_stop(fn, "a null marker text with a length, or a length of 0xfff0 or more", NULL);
	return marker_text(buf, str, length, fn);
}

uint32_t *sceAgcAcbPushMarkerSpan(struct agc_cb *buf, const char *str, uint32_t length, uint32_t color)
{
	ARIEL_CALL_HOT("%p, %p, %u, %#x", (void *)buf, (const void *)str, length, color);
	return marker_span(buf, str, length, __func__);
}

uint32_t *sceAgcAcbSetMarker(struct agc_cb *buf, const char *str, uint32_t color)
{
	ARIEL_CALL_HOT("%p, \"%s\", %#x", (void *)buf, str ? str : "(null)", color);
	uint32_t *p = marker_text(buf, str, marker_len(str, __func__), __func__);
	marker_pop(buf, 0xc0017900u, __func__);
	return p;
}

uint32_t *sceAgcAcbSetMarkerSpan(struct agc_cb *buf, const char *str, uint32_t length, uint32_t color)
{
	ARIEL_CALL_HOT("%p, %p, %u, %#x", (void *)buf, (const void *)str, length, color);
	uint32_t *p = marker_span(buf, str, length, __func__);
	marker_pop(buf, 0xc0017900u, __func__);
	return p;
}

/*
 * sceAgcAcbResetQueue(buf, op, state). The console (agcbuild_AcbResetQueue_b), 7
 * dwords: the Dcb form's two thread-trace tags alone, headers 0xc0027900 / 0xc0017900, no NOP and no
 * load. Where op and state go is the Dcb form's reading of one row (level 3). AnyPS5 writes a NOP
 * of its own that its driver reads as a dispatch reset; the console's words clear nothing. Stops:
 * the Dcb form's (op past 12 bits, state past 4).
 */
uint32_t *sceAgcAcbResetQueue(struct agc_cb *buf, uint32_t op, uint32_t state)
{
	ARIEL_CALL_HOT("%p, %#x, %#x", (void *)buf, op, state);
	if (op > 0xfffu || state > 0xfu)
		cb_stop(__func__, "an op past 12 bits or a state past 4", NULL);
	uint32_t *p = cb_alloc(buf, 7, __func__);
	p[0] = 0xc0027900u;
	p[1] = 0x342u;
	p[2] = 0xce200000u | op;
	p[3] = state << 2;
	p[4] = 0xc0017900u;
	p[5] = 0x342u;
	p[6] = 0xcea00000u;
	return p;
}

/*
 * sceAgcAcbJump(buf, cachePolicy, target, sizeInDwords): INDIRECT_BUFFER on the compute queue, with
 * no mode argument. The console (agcbuild_AcbJump_a-c): 0xc0023f00, the target with its low two bits
 * cleared, its high half, and dw3 IB_SIZE [19:0] masked, CACHE_POLICY [29:28] (policy & 3), and
 * 0x0f900000 in all three rows: CHAIN [20], VALID [23] and VMID [27:24] in mesa's mec
 * INDIRECT_BUFFER. So the compute jump always chains; the Dcb form's constant is 0x0f200000 with
 * CHAIN from its mode. The submission follows it on the CPU as it follows the Dcb jump
 * (agc_submit.c, sdk/PROPOSAL-dcb-jump.md 1B): the packet does not reach the GPU.
 */
uint32_t *sceAgcAcbJump(struct agc_cb *buf, uint8_t cachePolicy, const uint32_t *target, uint32_t sizeInDwords)
{
	ARIEL_CALL_HOT("%p, %u, %p, %u", (void *)buf, cachePolicy, (const void *)target, sizeInDwords);
	uint64_t t = (uint64_t)(uintptr_t)target;
	uint32_t *p = pkt(buf, PM4_OP_INDIRECT_BUFFER_AGC, 3, __func__);
	p[1] = (uint32_t)t & ~3u;
	p[2] = (uint32_t)(t >> 32);
	p[3] = 0x0f900000u | (uint32_t)(cachePolicy & 3u) << 28 | (sizeInDwords & 0xfffffu);
	return p;
}

/*
 * sceAgcAcbCondExec(buf, address, numDwords): the console's rows (agcbuild_AcbCondExec_a-c) are the
 * Dcb form's words, dw3 0 (mesa's mec COND_EXEC has CACHE_POLICY [26:25] there: the console leaves
 * it 0).
 */
uint32_t *sceAgcAcbCondExec(struct agc_cb *buf, const volatile uint32_t *address, uint32_t numDwords)
{
	ARIEL_CALL_HOT("%p, %p, %u", (void *)buf, (const void *)address, numDwords);
	uint64_t a = (uint64_t)(uintptr_t)address;
	uint32_t *p = pkt(buf, PM4_OP_COND_EXEC_AGC, 4, __func__);
	p[1] = (uint32_t)a & ~3u;
	p[2] = (uint32_t)(a >> 32);
	p[3] = 0;
	p[4] = numDwords & 0x3fffu;
	return p;
}

/*
 * sceAgcAcbDispatchIndirect(buf, args, modifier): DISPATCH_INDIRECT in the compute engine's form, the
 * arguments' address in the packet (mesa's mec DISPATCH_INDIRECT: addr_lo, addr_hi, initiator; the
 * graphics form takes an offset from SET_BASE). The console (agcbuild_AcbDispatchIndirect_a-c):
 * 0xc0021600, the address whole (an unaligned one taken), its high half, then sceAgcCbDispatch's
 * initiator (modifier & 0xa038) | 0x41.
 */
uint32_t *sceAgcAcbDispatchIndirect(struct agc_cb *buf, const volatile void *args, uint32_t modifier)
{
	ARIEL_CALL_HOT("%p, %p, %#x", (void *)buf, (const void *)args, modifier);
	uint64_t a = (uint64_t)(uintptr_t)args;
	uint32_t *p = pkt(buf, PM4_OP_DISPATCH_INDIRECT_AGC, 3, __func__);
	p[1] = (uint32_t)a;
	p[2] = (uint32_t)(a >> 32);
	p[3] = (modifier & 0xa038u) | 0x41u;
	return p;
}

/*
 * sceAgcAcbRewind(buf, initialState): sceAgcDcbRewind's REWIND (AnyPS5 Acb/src/Control.cpp:66 sends
 * both to one writer; level 2, no row; the console's size 8, agc_size_AcbRewind). Mesa sid.h: REWIND
 * on any ring from GFX8.
 */
uint32_t *sceAgcAcbRewind(struct agc_cb *buf, uint32_t initialState)
{
	ARIEL_CALL_HOT("%p, %u", (void *)buf, initialState);
	uint32_t *p = pkt(buf, PM4_OP_REWIND_AGC, 1, __func__);
	p[1] = (initialState & 1u) << 31;
	return p;
}

/*
 * Class A, step 2 (research/libSceAgc-spec/class-a.md): the compute queue's atomic and semaphore writers.
 *
 * sceAgcAcbAtomicMem(buf, atomicOp, command, address, cachePolicy, srcData, compareData,
 * loopInterval): ATOMIC_MEM, 9 dwords (agc_size_AcbAtomicMem 0x24). The order is the console's: in
 * its rows (agcbuild_AcbAtomicMem_a-c) the third register argument is the 64-bit address (dw2-3)
 * and the fifth the source data (dw4-5). AnyPS5 5e58891 Acb/src/Memory.cpp:37 names the arguments
 * with cachePolicy before the address; titles A and C's libSceJobManager.prx reaches the export
 * through a thunk that swaps its fourth and fifth arguments (mov rcx, r8; mov r8d, ecx), so the
 * console's fourth is the 32-bit value where AnyPS5 has cachePolicy. Fields: mesa
 * cp_pm4_table_data_gfx11.json, mec ATOMIC_MEM: atomic [6:0], command [11:8],
 * cache_policy [26:25] (no row shows it: the three rows' fourth arguments have their low two
 * bits clear), then addr, src_data, cmp_data, loop_interval [12:0]. compareData and loopInterval
 * come from the stack, where the rows' harness leaves what it leaves (the Dcb rows show 1 and 0xfff
 * there): they follow mesa's fields; the CP reads them only to compare or to loop.
 */
uint32_t *sceAgcAcbAtomicMem(struct agc_cb *buf, uint8_t atomicOp, uint8_t command,
			     const volatile void *address, uint32_t cachePolicy, uint64_t srcData,
			     uint64_t compareData, uint16_t loopInterval)
{
	ARIEL_CALL_HOT("%p, %#x, %u, %p, %u, %#llx, %#llx, %u", (void *)buf, atomicOp, command,
		       (const void *)address, cachePolicy, (unsigned long long)srcData,
		       (unsigned long long)compareData, loopInterval);
	uint64_t a = (uint64_t)(uintptr_t)address;
	uint32_t *p = pkt(buf, PM4_OP_ATOMIC_MEM_AGC, 8, __func__);
	p[1] = (atomicOp & 0x7fu) | (uint32_t)(command & 0xfu) << 8 | (cachePolicy & 3u) << 25;
	p[2] = (uint32_t)a;
	p[3] = (uint32_t)(a >> 32);
	p[4] = (uint32_t)srcData;
	p[5] = (uint32_t)(srcData >> 32);
	p[6] = (uint32_t)compareData;
	p[7] = (uint32_t)(compareData >> 32);
	p[8] = loopInterval & 0x1fffu;
	return p;
}

/*
 * sceAgcAcbMemSemaphore(buf, address, waitForMailbox, signalType, operation): 8 dwords, the Dcb
 * form's words (agcbuild_AcbMemSemaphore_a-c = agcbuild_DcbMemSemaphore_a-c), the tag first and the
 * pointer to it returned (retoff 0). The tag: SET_UCONFIG_REG of SQ_THREAD_TRACE_USERDATA_2/3
 * (uconfig 0x342, gfx10.json; the console's own wait and marker tags write it), 0xc902 with the
 * address's bits [47:32], then its low half whole. Then MEM_SEMAPHORE (0x39): the
 * address with its low three bits cleared, its high half, and Linux v6.12
 * drivers/gpu/drm/amd/amdgpu/nvd.h:110-113: SEM_USE_MAILBOX [16], SEM_SEL_SIGNAL_TYPE [20] (0
 * increment, 1 write 1), SEM_SEL [31:29] (6 signal, 7 wait). The rows: bit 20 is
 * signalType's bit 0, and the console writes operation & 7 and checks nothing (AnyPS5
 * Command/src/Control.cpp:32 refuses all but 6 and 7). waitForMailbox has its low bit clear in all
 * three rows. Argument order: AnyPS5 Acb/src/Sync.cpp:47, from another title's wrapper; titles A
 * and C's libSceJobManager.prx passes the operation last and 0 for the two flags when it is 7
 * (wait).
 */
uint32_t *sceAgcAcbMemSemaphore(struct agc_cb *buf, const volatile void *address, uint8_t waitForMailbox,
				uint8_t signalType, uint8_t operation)
{
	ARIEL_CALL_HOT("%p, %p, %u, %u, %u", (void *)buf, (const void *)address, waitForMailbox, signalType,
		       operation);
	uint64_t a = (uint64_t)(uintptr_t)address;
	uint32_t *p = cb_alloc(buf, 8u, __func__);
	p[0] = 0xc0027900u;
	p[1] = 0x342u;
	p[2] = 0xc9020000u | (uint32_t)(a >> 32 & 0xffffu);
	p[3] = (uint32_t)a;
	p[4] = PM4_PKT3(PM4_OP_MEM_SEMAPHORE_AGC, 2u);
	p[5] = (uint32_t)a & ~7u;
	p[6] = (uint32_t)(a >> 32);
	p[7] = (uint32_t)(operation & 7u) << 29 | (uint32_t)(signalType & 1u) << 20 |
	       (uint32_t)(waitForMailbox & 1u) << 16;
	return p;
}

/*
 * Class A, step 3 (research/libSceAgc-spec/class-a.md): the compute queue's flip, rendering wait and
 * workload markers.
 *
 * sceAgcAcbSetFlip(buf, videoOutHandle, displayBufferIndex, flipMode, flipArg) and
 * sceAgcAcbWaitUntilSafeForRendering(buf, videoOutHandle, displayBufferIndex): the console's rows
 * (prosper 3ea5cb9 agcbuild_AcbSetFlip_a-c, agcbuild_AcbWaitUntilSafeForRendering_a-c; three
 * handles in a process with no video-out port open) answered null and wrote nothing, as the Dcb
 * forms' rows. Signatures: AnyPS5 5e58891 Acb/src/Control.cpp:74,83 (the Dcb forms' arguments). For
 * an open port AnyPS5 writes the packets of its Dcb forms; Ariel writes its Dcb forms' private NOPs
 * (agc_private.h), with their stops. The compute submission does not carry them out yet
 * (agc_submit.c, not_on_compute: a stop by name).
 */
uint32_t *sceAgcAcbSetFlip(struct agc_cb *buf, uint32_t videoOutHandle, int32_t displayBufferIndex,
			   uint32_t flipMode, int64_t flipArg)
{
	ARIEL_CALL_HOT("%p, %u, %d, %u, %#llx", (void *)buf, videoOutHandle, displayBufferIndex, flipMode,
		       (unsigned long long)flipArg);
	return flip_packet(__func__, buf, videoOutHandle, displayBufferIndex, flipMode, flipArg);
}

uint32_t *sceAgcAcbWaitUntilSafeForRendering(struct agc_cb *buf, uint32_t videoOutHandle, uint32_t displayBufferIndex)
{
	ARIEL_CALL_HOT("%p, %u, %u", (void *)buf, videoOutHandle, displayBufferIndex);
	return wait_packet(__func__, buf, videoOutHandle, displayBufferIndex);
}

/*
 * The workload markers, as the author of a public gist measured them on a PS5, firmware 13.60 (linked
 * from AnyPS5 5e58891 docs/dev/debt/libSceAgc.md, "sceAgcDcbSetWorkload*"; gist orezraey/befe7632, no
 * licence stated: facts only, none of its data is here, THIRD-PARTY.md). Signatures: the probe's
 * (buf, stream, ids, count), (buf, stream, id), (buf, stream). For a stream
 * sceAgcDriverRegisterWorkloadStream has not registered all three answer null and write nothing
 * (also prosper's rows agcbuild_AcbSetWorkload*_a-c); the stream is checked before the ids are read
 * (a null list with an unregistered stream: null, no fault). For a registered stream the pointer to
 * the first word is returned. The words, as measured:
 * - a tag, SET_UCONFIG_REG of SQ_THREAD_TRACE_USERDATA_2/3 (uconfig 0x342, gfx10.json): 0xcc000000
 *   | stream and the mask's low half (active, inactive), or 0xcd000000 + id * 32 + stream alone
 *   (complete); then (active, inactive) a WRITE_DATA of the mask's high half to the same USERDATA_3,
 *   0x06010000 = mesa mec WRITE_DATA dst_sel 0 (a register), addr_incr [16], cache_policy [26:25] 3,
 *   address 0xc343 (uconfig 0x343), high 0. Thread-trace user data, inert with no trace running.
 * - (active, complete) an ATOMIC_MEM on the stream's 64-bit word of the console's workload table
 *   (AGC_WORKLOAD_TABLE + 8 * stream): atomic 0x67 (mesa amd_cp_packets_gfx12.h
 *   V_1E1_GL2_OP_ATOMIC_SWAP_64: the mask replaces the stream's) or 0x75 (ATOMIC_AND_64 with ~(1 <<
 *   id): the workload's bit cleared), command 2, cache_policy 0, compare and loop interval 0. The
 *   Acb form's words differ from the Dcb form's in the headers' low byte (0x00 for 0x04) and
 *   ATOMIC_MEM bit 30 (0 for 1), measured; the Dcb forms are not written here (no title imports
 *   them).
 * The pointer given to RegisterWorkloadStream is never written (measured). The table is the system's,
 * not the title's memory: the submission stops at both the register write and the atomic by name.
 * Stops on the console: none measured other than a null buffer (it faults); Ariel stops by name there.
 */
static bool workload_stream(const char *fn, const struct agc_cb *buf, uint32_t streamId)
{
	if (!ariel_agc_workload_stream_registered(streamId))
		return false;
	if (!buf)
		cb_stop(fn, "a null command buffer with a registered stream (the console faults)", NULL);
	return true;
}

/* the tag and the high half's WRITE_DATA: 9 dwords at p */
static void workload_tag(uint32_t *p, uint32_t streamId, uint64_t mask)
{
	p[0] = 0xc0027900u;
	p[1] = 0x342u;
	p[2] = 0xcc000000u | streamId;
	p[3] = (uint32_t)mask;
	p[4] = 0xc0033700u;
	p[5] = 0x06010000u;
	p[6] = 0xc343u;
	p[7] = 0;
	p[8] = (uint32_t)(mask >> 32);
}

/* the ATOMIC_MEM on the stream's word of the table: 9 dwords at p */
static void workload_atomic(uint32_t *p, uint32_t op, uint32_t streamId, uint64_t src)
{
	uint64_t a = AGC_WORKLOAD_TABLE + 8ull * streamId;
	p[0] = 0xc0071e00u;
	p[1] = (PKT_MUT(19) ? 0x100u : 0x200u) | op;
	p[2] = (uint32_t)a;
	p[3] = (uint32_t)(a >> 32);
	p[4] = (uint32_t)src;
	p[5] = (uint32_t)(src >> 32);
	p[6] = 0;
	p[7] = 0;
	p[8] = 0;
}

/* active: 18 dwords; null for a null list, a count of 0 or past 63, an id past 63, an id twice */
uint32_t *sceAgcAcbSetWorkloadsActive(struct agc_cb *buf, uint32_t streamId, const uint32_t *workloadIds,
				      uint32_t workloadCount)
{
	ARIEL_CALL_HOT("%p, %u, %p, %u", (void *)buf, streamId, (const void *)workloadIds, workloadCount);
	if (!workload_stream(__func__, buf, streamId))
		return NULL;
	if (!workloadIds || workloadCount == 0 || workloadCount > 63u)
		return NULL;
	uint64_t mask = 0;
	for (uint32_t k = 0; k < workloadCount; k++) {
		if (workloadIds[k] > 63u || (mask >> workloadIds[k] & 1u))
			return NULL;
		mask |= 1ull << workloadIds[k];
	}
	uint32_t *p = cb_alloc(buf, 18u, __func__);
	workload_tag(p, streamId, mask);
	workload_atomic(p + 9, 0x67u, streamId, mask);
	return p;
}

/* complete: 12 dwords; null for an id past 63 */
uint32_t *sceAgcAcbSetWorkloadComplete(struct agc_cb *buf, uint32_t streamId, uint32_t workloadId)
{
	ARIEL_CALL_HOT("%p, %u, %u", (void *)buf, streamId, workloadId);
	if (!workload_stream(__func__, buf, streamId) || workloadId > 63u)
		return NULL;
	uint32_t *p = cb_alloc(buf, 12u, __func__);
	p[0] = 0xc0017900u;
	p[1] = 0x342u;
	p[2] = 0xcd000000u + workloadId * 32u + streamId;
	workload_atomic(p + 3, 0x75u, streamId, ~(1ull << workloadId));
	return p;
}

/* inactive: 9 dwords, the tag with an empty mask, no atomic */
uint32_t *sceAgcAcbSetWorkloadStreamInactive(struct agc_cb *buf, uint32_t streamId)
{
	ARIEL_CALL_HOT("%p, %u", (void *)buf, streamId);
	if (!workload_stream(__func__, buf, streamId))
		return NULL;
	uint32_t *p = cb_alloc(buf, 9u, __func__);
	workload_tag(p, streamId, 0);
	return p;
}
