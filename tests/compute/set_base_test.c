// SPDX-License-Identifier: MIT
/*
 * Project Ariel - SET_BASE's indirect base per shader type on the gfx ring (title F, 2026-12-18).
 *
 * Question: does the CP keep one indirect-argument base (SET_BASE base index 1) for graphics and
 * another for compute, chosen by the header's SHADER_TYPE bit (bit 1), or one base that the last
 * SET_BASE of either type overwrites? Title F's buffer #34086 (stop dump 905-20261218T160539Z) sets
 * the graphics base, draws indirectly, sets the compute base (header 0xc0021102) for its
 * DISPATCH_INDIRECTs, then draws indirectly again with an offset into the graphics base; its GPU
 * stopped in that stretch. Mesa (radv_cmd_buffer.c, si_compute.c) sets the base right before every
 * indirect packet, so it relies on neither behaviour: this is measured, not taken from a source.
 *
 * Every frame sets both bases, each to a valid argument block, so no case reads an unset base:
 *   A (graphics-type SET_BASE target) = { 1, 1, 1 } -> the fill writes 64 dwords
 *   B (compute-type SET_BASE target)  = { 3, 1, 1 } -> the fill writes 192 dwords
 * then one DISPATCH_INDIRECT (data offset 0) of the SDK's fill shader (fill.s: one dword per thread,
 * 64 threads per workgroup), its header with or without SHADER_TYPE: title F's packet is 0xc0011600,
 * without it; RADV sets it (PKT3_SHADER_TYPE_S(1)). The count of dwords the fill wrote names the base
 * the CP read.
 *   control-a: both bases A (expects 64); control-b: both bases B (expects 192): the check sees both.
 *   gfx-last: compute SET_BASE B, then graphics SET_BASE A.
 *   compute-last: graphics SET_BASE A, then compute SET_BASE B.
 * One base: gfx-last 64, compute-last 192. Two bases, the dispatch on the compute one: 192 and 192;
 * on the graphics one: 64 and 64. The RADV form (with SHADER_TYPE) runs first with its own controls,
 * so its answer is printed even if title F's form (the packet of the stopped stretch) hangs.
 * Packets: SET_BASE (0x11) body { base index 1, address low (bits 2:0 clear), address high }
 * (mesa sid.h PKT3_SET_BASE, S_111_BASE_INDEX; agc_cb.c sceAgcDcbSetBaseIndirectArgs);
 * DISPATCH_INDIRECT (0x16) body { data offset, initiator } (mesa radv_cmd_buffer.c, the gfx-ring form).
 *
 * Exit: 0 every case ran and the controls passed (the answer is printed), 1 setup, 2 fence timeout,
 * 3 a control or a case wrote a count that is neither 64 nor 192.
 */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "ariel/cmdbuf.h"
#include "ariel/compute.h"
#include "ariel/device.h"
#include "ariel/heap.h"
#include "ariel/ring.h"

#include "fill_bin.h"

#define TIMEOUT_NS      3000000000ull
#define WG_THREADS      64u
#define AREA_DW         1024u
#define MARK            0x6A6A6A6Au
#define VALUE           0x5E7BA5E0u
#define OP_SET_BASE     0x11u           /* mesa sid.h PKT3_SET_BASE */
#define OP_DISPATCH_IND 0x16u           /* mesa sid.h PKT3_DISPATCH_INDIRECT */

static bool set_base(struct ariel_cmdbuf *cb, bool compute, uint64_t va)
{
	uint32_t *p = ariel_cmd_reserve(cb, 4);
	if (!p)
		return false;
	p[0] = PM4_PKT3(OP_SET_BASE, 2) | (compute ? PM4_SHADER_TYPE_COMPUTE : 0);
	p[1] = 1;
	p[2] = (uint32_t)va & ~7u;
	p[3] = (uint32_t)(va >> 32);
	return true;
}

struct kase {
	const char *name;
	int order;              /* 0 both A, 1 both B, 2 compute B then graphics A, 3 graphics A then compute B */
	bool type_bit;          /* the DISPATCH_INDIRECT header's SHADER_TYPE */
	int want;               /* controls only: 64 or 192; -1 = the measurement */
};

int main(void)
{
	static const struct kase cases[] = {
		{ "control-a-typebit", 0, true, 64 }, { "control-b-typebit", 1, true, 192 },
		{ "gfx-last-typebit", 2, true, -1 }, { "compute-last-typebit", 3, true, -1 },
		{ "control-a", 0, false, 64 }, { "control-b", 1, false, 192 },
		{ "gfx-last", 2, false, -1 }, { "compute-last", 3, false, -1 },
	};
	int rc = 1;
	struct ariel_device d;
	struct ariel_heap vram = { 0 }, upload = { 0 }, readback = { 0 };
	struct ariel_ring ring;
	if (ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	if (ariel_heap_create(&d, &vram, "vram", ARIEL_HEAP_VRAM, 2 << 20, true) ||
	    ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, 2 << 20, true))
		goto out;
	struct ariel_cs cs;
	struct ariel_cs_desc desc = {
		.code = fill_code, .code_bytes = sizeof fill_code, .vgprs = 3, .user_sgprs = 3,
		.tgid_x = true, .tidig_comp_cnt = 0, .block = { WG_THREADS, 1, 1 }, .wave32 = false,
	};
	if (ariel_cs_load(&cs, &d, &vram, &desc))
		goto out;
	struct ariel_alloc args, dst;
	if (!ariel_heap_alloc(&upload, 512, 256, &args) || !ariel_heap_alloc(&readback, AREA_DW * 4, 256, &dst))
		goto out;
	uint32_t *a = args.cpu;
	memset(a, 0, 512);
	a[0] = 1, a[1] = 1, a[2] = 1;           /* A at +0 */
	a[64] = 3, a[65] = 1, a[66] = 1;        /* B at +256 */
	const uint64_t va_a = args.va, va_b = args.va + 256;
	printf("[args] A at 0x%" PRIx64 " = {1,1,1} (64 dwords), B at 0x%" PRIx64 " = {3,1,1} (192 dwords)\n", va_a, va_b);
	if (ariel_ring_init(&ring, &d, &upload, &readback, 1, 64 << 10, NULL))
		goto out;
	int got[8], bad = 0;
	for (unsigned k = 0; k < sizeof cases / sizeof cases[0]; k++) {
		const struct kase *c = &cases[k];
		struct ariel_frame fr;
		if (ariel_ring_begin(&ring, &fr, TIMEOUT_NS)) {
			rc = 2;
			goto out;
		}
		ariel_cmd_fill(&fr.cb, dst.va, AREA_DW * 4, MARK, true);
		uint32_t user[3] = { (uint32_t)dst.va, (uint32_t)(dst.va >> 32), VALUE };
		/* the SDK's dispatch state; its 5-dword DISPATCH_DIRECT is replaced below */
		if (!ariel_cmd_dispatch(&fr.cb, &cs, user, 1, 1, 1))
			goto out;
		if (fr.cb.cdw < 5 || fr.cb.buf[fr.cb.cdw - 5] != (PM4_PKT3(PM4_OP_DISPATCH_DIRECT, 3) | PM4_SHADER_TYPE_COMPUTE)) {
			fprintf(stderr, "[error] the SDK's dispatch did not end with DISPATCH_DIRECT\n");
			goto out;
		}
		fr.cb.cdw -= 5;
		bool ok;
		switch (c->order) {
		case 0: ok = set_base(&fr.cb, false, va_a) && set_base(&fr.cb, true, va_a); break;
		case 1: ok = set_base(&fr.cb, false, va_b) && set_base(&fr.cb, true, va_b); break;
		case 2: ok = set_base(&fr.cb, true, va_b) && set_base(&fr.cb, false, va_a); break;
		default: ok = set_base(&fr.cb, false, va_a) && set_base(&fr.cb, true, va_b); break;
		}
		uint32_t *p = ok ? ariel_cmd_reserve(&fr.cb, 3) : NULL;
		if (!p)
			goto out;
		p[0] = PM4_PKT3(OP_DISPATCH_IND, 1) | (c->type_bit ? PM4_SHADER_TYPE_COMPUTE : 0);
		p[1] = 0;
		p[2] = CS_INIT_COMPUTE_SHADER_EN | CS_INIT_ORDER_MODE;   /* title F's 0x41 */
		ariel_cmd_cs_partial_flush(&fr.cb);
		if (ariel_ring_submit(&ring, &fr))
			goto out;
		if (ariel_ring_wait_frame(&ring, &fr, TIMEOUT_NS)) {
			printf("[ERROR] %s: the fence did not signal\n", c->name);
			rc = 2;
			goto out;
		}
		const volatile uint32_t *o = dst.cpu;
		unsigned n = 0, prefix = 0;
		for (unsigned i = 0; i < AREA_DW; i++)
			n += o[i] == VALUE;
		while (prefix < AREA_DW && o[prefix] == VALUE)
			prefix++;
		got[k] = (int)n;
		bool shape = n == prefix && (n == 64 || n == 192);
		const char *base = n == 64 ? "A, the graphics-type target" : n == 192 ? "B, the compute-type target" : "neither";
		printf("[%s] %s (dispatch header %08x): %u dwords written (%s)%s\n",
		       c->want < 0 ? "case" : ((int)n == c->want && shape ? "ok" : "ERROR"), c->name, p[0], n, base,
		       shape ? "" : ", not a 64- or 192-dword prefix");
		if (!shape || (c->want >= 0 && (int)n != c->want))
			bad++;
		if (k % 4 != 3)
			continue;
		if (bad) {
			rc = 3;
			goto out;
		}
		int g = got[k - 1], cl = got[k];
		printf("[answer] dispatch header %s SHADER_TYPE: %s\n", c->type_bit ? "with" : "without",
		       g == 64 && cl == 192 ? "ONE base: the last SET_BASE of either type wins" :
		       g == 192 && cl == 192 ? "two bases: the dispatch reads the compute-type one" :
		       g == 64 && cl == 64 ? "two bases: the dispatch reads the graphics-type one" :
					     "order-dependent in another way (see the cases)");
	}
	rc = 0;
out:
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_heap_destroy(&vram);
	ariel_device_close(&d);
	return rc;
}
