// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the console's context-state packets on this board (sdk/PROPOSAL-context-state.md,
 * "The measurement"; research/libSceAgc-spec/context-state-op-and-board.md, "sceAgcDcbContextStateOp_0100, the four operations").
 *
 * ONLY WITH THE AUTHOR AT THE BOARD (tests/plans/core-ctxstate.tests). Run 2026-11-23: readback
 * to pushclear-pop pass; "cc" hung the whole board (docs/BOARD-FACTS/hardware-ngg-cp-shaders.md,
 * "The context-state packets"); after the reset atomic, block, block-int, op3-op2-nocc and
 * full-nocc passed; push-2sub (two submissions) added after the author's approval. Before then no case had run on gfx1013: Mesa writes CLEAR_STATE with body 0 only (radv_queue.c:704, si_state.c:4882) and never
 * turns the CP's shadowing on without LOAD_* packets (ac_shadowed_regs.c:3070), and amdgpu sets
 * up no shadow memory on GFX10 (no emit_gfx_shadow in gfx_v10_0.c; cp_gfx_shadow is GFX11's,
 * gfx_v11_0.c:699). A packet the microcode does not expect can hang the graphics ring.
 *
 * The question: does the CP take CLEAR_STATE 1 / 2 / 3 (push_state, pop_state, push_clear_state:
 * mesa src/amd/packets/cp_pm4_table_data_gfx11.json, the GFX11 table, none exists for GFX10) and
 * CONTEXT_CONTROL 0 0x80018001 / 0x80018003 from a user IB, and does the pop put a context
 * register back. Also the three packets of the console's 22-dword block on the library's label
 * (COND_EXEC, ATOMIC_MEM on the PFP, RELEASE_MEM with INT_SEL 4).
 *
 * How it is observed: one context register with no effect while nothing draws, CB_BLEND_RED
 * (0x28414, mesa gfx10.json), is written with SET_CONTEXT_REG and read back into memory with
 * COPY_DATA from a register (src 0) to memory (dst 5) with write confirm: the kernel's own
 * register read (linux gfx_v10_0.c gfx_v10_0_ring_emit_rreg, on the KIQ) and mesa's sid.h
 * COPY_DATA_REG / COPY_DATA_DST_MEM. Whether that read follows a context register in a user IB is
 * itself not known: the case "readback" is the control that proves it, and every other case
 * repeats it in its own IB before judging (exit 5 when the read does not follow the writes).
 *
 * One case per run, one IB per case. Every IB opens and closes with the words the kernel's
 * clear-state buffer and the SDK preamble use (CONTEXT_CONTROL 0x80000000 0x80000000, CLEAR_STATE
 * 0: linux amdgpu_gfx.c amdgpu_gfx_csb_preamble_start / _end, sdk/src/draw.c emit_preamble), so the
 * shadow enables a case turns on do not outlive it.
 *
 * The fence is waited for 15 s: past amdgpu's 10 s job timeout (linux v6.18.62 amdgpu_device.c:4370),
 * so a hung packet ends in the kernel's ring reset and this program still reports (exit 2).
 *
 * Exit codes: 0 the packets ran and did what the console's words need, 1 setup, 2 the fence did
 * not signal (a hang: read the kernel log), 3 they ran and did something else (the values are
 * printed: an answer, not a fault of the probe), 5 the register read-back control failed.
 */
#define _GNU_SOURCE
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ariel/cmdbuf.h"
#include "ariel/device.h"
#include "ariel/draw.h"
#include "ariel/heap.h"

#define TIMEOUT_NS      15000000000ull
#define R_CB_BLEND_RED  0x28414u                /* mesa gfx10.json; context offset 0x105 */
#define VAL_A           0x3e800000u             /* 0.25f */
#define VAL_B           0x3f400000u             /* 0.75f */
#define VAL_C           0x3f000000u             /* 0.5f */
#define UNSET           0xdeadbeefu

/* linux nvd.h: PACKET3_COND_EXEC 0x22, PACKET3_ATOMIC_MEM 0x1E, PACKET3_LOAD_CONTEXT_REG_INDEX 0x9F */
#define OP_COND_EXEC              0x22u
#define OP_ATOMIC_MEM             0x1eu
#define OP_LOAD_CONTEXT_REG_INDEX 0x9fu

static struct ariel_cmdbuf cb;
static struct ariel_alloc out, label, list;
static unsigned n_rd;
static unsigned g_op3_dw, g_op2_dw;     /* the case "full": the dwords of its operation 3 and operation 2 */

static void w(unsigned n, const uint32_t *v)
{
	uint32_t *p = ariel_cmd_reserve(&cb, n);
	if (p)
		memcpy(p, v, n * 4u);
}
#define W(...) w(sizeof (uint32_t[]){ __VA_ARGS__ } / 4u, (uint32_t[]){ __VA_ARGS__ })

/* SET_CONTEXT_REG of one register, 3 dwords: the count, the offset in dwords from 0x28000, the value
 * (linux gfx_v10_0.c gfx_v10_0_cp_gfx_start; sdk/src/draw.c set_regs) */
static void set(uint32_t v)
{
	W(PM4_PKT3(PM4_OP_SET_CONTEXT_REG, 1), (R_CB_BLEND_RED - ARIEL_CONTEXT_REG_BASE) >> 2, v);
}
/* CONTEXT_CONTROL: dword 1 the load enables, dword 2 the shadow enables, bit 31 of each = update */
static void cc(uint32_t load, uint32_t shadow) { W(PM4_PKT3(PM4_OP_CONTEXT_CONTROL, 1), load, shadow); }
/* CLEAR_STATE: cmd [3:0] */
static void cs(uint32_t cmd) { W(PM4_PKT3(PM4_OP_CLEAR_STATE, 0), cmd); }
/* the register into out[n_rd] */
static void rd(void)
{
	uint64_t va = out.va + 4u * n_rd++;
	W(PM4_PKT3(PM4_OP_COPY_DATA, 4), COPY_DATA_SRC_SEL(0) | COPY_DATA_DST_SEL(COPY_DATA_DST_MEM) | COPY_DATA_WR_CONFIRM,
	  R_CB_BLEND_RED >> 2, 0, (uint32_t)va, (uint32_t)(va >> 32));
}
/* COND_EXEC, the GFX7+ form (mesa ac_cmdbuf_cp.c ac_emit_cp_cond_exec; linux gfx_v10_0.c
 * gfx_v10_0_ring_emit_init_cond_exec): the next `count` dwords run only if the dword at va is not 0 */
static void cond_exec(uint64_t va, uint32_t count)
{
	W(PM4_PKT3(OP_COND_EXEC, 3), (uint32_t)va & ~3u, (uint32_t)(va >> 32), 0, count & 0x3fffu);
}
/* the console's ATOMIC_MEM (research/libSceAgc-spec/class-a.md): 0xc0071e00, 0x40000267 = atomic 0x67,
 * command 2 (wait for write confirmation), engine_sel 1 (the PFP: the GFX11 table's pfp ATOMIC_MEM),
 * the address, the 64-bit source, compare 0, loop interval 6 (linux nvd.h PACKET3_ATOMIC_MEM__*) */
static void atomic(uint64_t va, uint64_t src)
{
	W(PM4_PKT3(OP_ATOMIC_MEM, 7), 0x40000267u, (uint32_t)va, (uint32_t)(va >> 32), (uint32_t)src, (uint32_t)(src >> 32),
	  0, 0, 6);
}
/* the console's RELEASE_MEM of the block (OpenAGC 3c7e807, level 3; the fields: linux nvd.h
 * PACKET3_RELEASE_MEM_*): BOTTOM_OF_PIPE_TS (0x28), event index 5, cache policy 3; DST_SEL 1,
 * INT_SEL 4, no data; the context id 0x08100000 + operation */
static void release_int(uint32_t op)
{
	W(PM4_PKT3(PM4_OP_RELEASE_MEM, 6), 0x06000528u, 0x04010000u, 0, 0, 0, 0, 0x08100000u + op);
}
/* the 22 dwords S(op) on the label */
static void s_block(uint32_t op)
{
	bool push = op == 1u || op == 3u;
	cond_exec(label.va + (push ? 0u : 4u), 8);
	release_int(op);
	atomic(label.va, push ? 1ull : 0x100000000ull);
}
static void open_ib(void) { cc(CONTEXT_CONTROL_UPDATE, CONTEXT_CONTROL_UPDATE); cs(0); }

struct probe_case {
	const char *name, *what;
	int (*run)(const volatile uint32_t *o, const volatile uint32_t *l);
	void (*record)(void);
};

/* every case: the control first, in its own IB (o[0], o[1]) */
static void rec_control(void) { set(VAL_A); rd(); set(VAL_B); rd(); }
static int control_ok(const volatile uint32_t *o)
{
	bool ok = o[0] == VAL_A && o[1] == VAL_B;
	printf("[%s] control: the register read back follows SET_CONTEXT_REG: %#x then %#x (want %#x then %#x)\n",
	       ok ? "ok" : "ERROR", o[0], o[1], VAL_A, VAL_B);
	return ok ? 0 : 5;
}

static void rec_readback(void) { }
static int run_readback(const volatile uint32_t *o, const volatile uint32_t *l) { return 0; }

static void rec_clear(void) { set(VAL_A); cs(0); rd(); }
static int run_clear(const volatile uint32_t *o, const volatile uint32_t *l)
{
	printf("[answer] after CLEAR_STATE 0 the register reads %#x (it was %#x)\n", o[2], VAL_A);
	return o[2] != VAL_A ? 0 : 3;
}

static void rec_push_pop(void) { set(VAL_A); cs(1); rd(); set(VAL_B); rd(); cs(2); rd(); }
static int judge_pop(uint32_t pushed, uint32_t want_pushed, uint32_t inside, uint32_t popped)
{
	printf("[answer] after the push %#x (want %#x), written inside %#x (want %#x), after the pop %#x: %s\n", pushed,
	       want_pushed, inside, VAL_B, popped,
	       popped == VAL_A ? "the pop put the register back" :
	       popped == VAL_B ? "the pop did NOT put it back (the value written inside stays)" : "neither value");
	return pushed == want_pushed && inside == VAL_B && popped == VAL_A ? 0 : 3;
}
static int run_push_pop(const volatile uint32_t *o, const volatile uint32_t *l)
{
	return judge_pop(o[2], VAL_A, o[3], o[4]);
}

/* o[2] the clear state's value, then CLEAR_STATE 3 must give it again and the pop VAL_A */
static void rec_pushclear_pop(void) { set(VAL_A); cs(0); rd(); set(VAL_A); cs(3); rd(); set(VAL_B); rd(); cs(2); rd(); }
static int run_pushclear_pop(const volatile uint32_t *o, const volatile uint32_t *l)
{
	printf("[info] the clear state's value: %#x\n", o[2]);
	return judge_pop(o[3], o[2], o[4], o[5]);
}

/* CONTEXT_CONTROL alone, a register write under it, then the enables back */
static void rec_cc(void)
{
	set(VAL_A); cc(0, 0x80018001u); set(VAL_B); rd(); cc(0, 0x80018003u); set(VAL_C); rd();
}
static int run_cc(const volatile uint32_t *o, const volatile uint32_t *l)
{
	printf("[answer] a write under shadow enables 0x80018001 reads %#x (want %#x), under 0x80018003 %#x (want %#x)\n",
	       o[2], VAL_B, o[3], VAL_C);
	return o[2] == VAL_B && o[3] == VAL_C ? 0 : 3;
}

/* operations 1 and 2 without the block: the plain form's words, then the pop's */
static void rec_op1_op2(void)
{
	set(VAL_A); cc(0, 0x80018001u); cs(1); rd(); set(VAL_B); rd(); cc(0, 0x80018003u); cs(2); rd();
}

/* operations 3 and 2 without the block: the push, the defaults list (one pair), a write, the pop */
static void rec_op3_op2(void)
{
	uint32_t *pair = list.cpu;
	pair[0] = (R_CB_BLEND_RED - ARIEL_CONTEXT_REG_BASE) >> 2;
	pair[1] = VAL_C;
	set(VAL_A); cc(0, 0x80018001u); cs(1);
	W(PM4_PKT3(OP_LOAD_CONTEXT_REG_INDEX, 3), (uint32_t)list.va & ~3u, (uint32_t)(list.va >> 32), 0x80000000u, 1);
	rd(); set(VAL_B); rd(); cc(0, 0x80018003u); cs(2); rd();
}
static int run_op3_op2(const volatile uint32_t *o, const volatile uint32_t *l)
{
	return judge_pop(o[2], VAL_C, o[3], o[4]);
}

/* COND_EXEC on the label {0, 1}: the write guarded by dword 0 is skipped, the one by dword 1 runs */
static void rec_cond_exec(void)
{
	set(VAL_A); cond_exec(label.va, 3); set(VAL_B); rd(); cond_exec(label.va + 4u, 3); set(VAL_C); rd();
}
static int run_cond_exec(const volatile uint32_t *o, const volatile uint32_t *l)
{
	printf("[answer] guarded by a 0 dword the write was %s (reads %#x), by a non-zero one %s (reads %#x)\n",
	       o[2] == VAL_A ? "skipped" : "NOT skipped", o[2], o[3] == VAL_C ? "run" : "NOT run", o[3]);
	return o[2] == VAL_A && o[3] == VAL_C ? 0 : 3;
}

/* the console's ATOMIC_MEM on the label {0, 1}: source 1 must leave {1, 0} */
static void rec_atomic(void) { atomic(label.va, 1ull); }
static int run_atomic(const volatile uint32_t *o, const volatile uint32_t *l)
{
	printf("[answer] the label after ATOMIC_MEM (atomic 0x67, source 1): {%#x, %#x} (want {0x1, 0})\n", l[0], l[1]);
	return l[0] == 1u && l[1] == 0u ? 0 : 3;
}

/* the whole block of operation 3: on the label {0, 1} the RELEASE_MEM is skipped; "block-int" starts
 * from {1, 0} (main), so it runs and asks for an interrupt */
static void rec_block(void) { s_block(3); }
static int run_block(const volatile uint32_t *o, const volatile uint32_t *l)
{
	printf("[answer] the label after the block of operation 3: {%#x, %#x} (want {0x1, 0})\n", l[0], l[1]);
	return l[0] == 1u && l[1] == 0u ? 0 : 3;
}

/* operation 3, then a write, then operation 2, every word as the console's */
static void rec_full(void)
{
	uint32_t *pair = list.cpu;
	pair[0] = (R_CB_BLEND_RED - ARIEL_CONTEXT_REG_BASE) >> 2;
	pair[1] = VAL_C;
	set(VAL_A);
	unsigned at = cb.cdw;
	s_block(3); cc(0, 0x80018001u); cs(1);
	W(PM4_PKT3(OP_LOAD_CONTEXT_REG_INDEX, 3), (uint32_t)list.va & ~3u, (uint32_t)(list.va >> 32), 0x80000000u, 1);
	g_op3_dw = cb.cdw - at;
	rd(); set(VAL_B); rd();
	at = cb.cdw;
	cc(0, 0x80018003u); s_block(2); cs(2);
	g_op2_dw = cb.cdw - at;
	rd();
}
static int run_full(const volatile uint32_t *o, const volatile uint32_t *l)
{
	int r = judge_pop(o[2], VAL_C, o[3], o[4]);
	printf("[answer] the label after operations 3 and 2: {%#x, %#x} (want {0, 0x1})\n", l[0], l[1]);
	return r ? r : (l[0] == 0u && l[1] == 1u ? 0 : 3);
}

/* The same two without CONTEXT_CONTROL's shadow enables: "cc" (0 0x80018001 / 0x80018003 with no
 * shadow memory) hung the whole board on 2026-11-23 (docs/BOARD-FACTS/hardware-ngg-cp-shaders.md,
 * "The context-state packets"), so these ask whether the push, the defaults list, the label block
 * and the pop do what the console's words need without them. */
static void rec_op3_op2_nocc(void)
{
	uint32_t *pair = list.cpu;
	pair[0] = (R_CB_BLEND_RED - ARIEL_CONTEXT_REG_BASE) >> 2;
	pair[1] = VAL_C;
	set(VAL_A); cs(1);
	W(PM4_PKT3(OP_LOAD_CONTEXT_REG_INDEX, 3), (uint32_t)list.va & ~3u, (uint32_t)(list.va >> 32), 0x80000000u, 1);
	rd(); set(VAL_B); rd(); cs(2); rd();
}
static void rec_full_nocc(void)
{
	uint32_t *pair = list.cpu;
	pair[0] = (R_CB_BLEND_RED - ARIEL_CONTEXT_REG_BASE) >> 2;
	pair[1] = VAL_C;
	set(VAL_A);
	unsigned at = cb.cdw;
	s_block(3); cs(1);
	W(PM4_PKT3(OP_LOAD_CONTEXT_REG_INDEX, 3), (uint32_t)list.va & ~3u, (uint32_t)(list.va >> 32), 0x80000000u, 1);
	g_op3_dw = cb.cdw - at;
	rd(); set(VAL_B); rd();
	at = cb.cdw;
	s_block(2); cs(2);
	g_op2_dw = cb.cdw - at;
	rd();
}

/*
 * push-2sub: operation 3 (every word but CONTEXT_CONTROL's) ends the first submission; the second
 * starts with the system's preamble Ariel writes before each title buffer (ariel_cmd_gfx_system_preamble:
 * CONTEXT_CONTROL update, CLEAR_STATE 0, RADV's GFX10 preamble, the console's initial context), with
 * the kernel's own packets between the two submissions, then operation 2 (sdk/PROPOSAL-context-state.md,
 * "To decide" 4: a push in one submitted buffer and its pop in a later one). Reads: o[2] after the
 * push (the list's VAL_C), o[3] the write inside (VAL_B), o[4] after the preamble, o[5] after the pop.
 * o[4] must differ from VAL_A, else the pop's answer cannot be told from the preamble's (exit 5).
 */
static void rec_2sub_a(void)
{
	uint32_t *pair = list.cpu;
	pair[0] = (R_CB_BLEND_RED - ARIEL_CONTEXT_REG_BASE) >> 2;
	pair[1] = VAL_C;
	set(VAL_A);
	s_block(3); cs(1);
	W(PM4_PKT3(OP_LOAD_CONTEXT_REG_INDEX, 3), (uint32_t)list.va & ~3u, (uint32_t)(list.va >> 32), 0x80000000u, 1);
	rd(); set(VAL_B); rd();
}
static bool rec_2sub_b(const struct ariel_gfx_device *g)
{
	if (!ariel_cmd_gfx_system_preamble(&cb, g, NULL))
		return false;
	rd(); s_block(2); cs(2); rd();
	return true;
}
static int run_2sub(const volatile uint32_t *o, const volatile uint32_t *l)
{
	printf("[info] after the system's preamble the register reads %#x\n", o[4]);
	if (o[4] == VAL_A) {
		printf("[ERROR] the preamble left the pushed value %#x: the pop cannot be judged\n", VAL_A);
		return 5;
	}
	int r = judge_pop(o[2], VAL_C, o[3], o[5]);
	printf("[answer] the label after operations 3 and 2 in two submissions: {%#x, %#x} (want {0, 0x1})\n", l[0], l[1]);
	return r ? r : (l[0] == 0u && l[1] == 1u ? 0 : 3);
}

static const struct probe_case k_cases[] = {
	{ "readback", "the control alone: SET_CONTEXT_REG then COPY_DATA from the register", run_readback, rec_readback },
	{ "clear", "CLEAR_STATE 0 (what Mesa and the SDK write) seen by the read-back", run_clear, rec_clear },
	{ "cond-exec", "COND_EXEC on a label, both ways", run_cond_exec, rec_cond_exec },
	{ "push-pop", "CLEAR_STATE 1, a write, CLEAR_STATE 2", run_push_pop, rec_push_pop },
	{ "pushclear-pop", "CLEAR_STATE 3, a write, CLEAR_STATE 2", run_pushclear_pop, rec_pushclear_pop },
	{ "cc", "CONTEXT_CONTROL 0 0x80018001 and 0 0x80018003 with a register write under each", run_cc, rec_cc },
	{ "op1-op2", "operations 1 and 2 without the label block", run_push_pop, rec_op1_op2 },
	{ "op3-op2", "operations 3 and 2 without the label block", run_op3_op2, rec_op3_op2 },
	{ "atomic", "the console's ATOMIC_MEM on the PFP", run_atomic, rec_atomic },
	{ "block", "the 22-dword block of operation 3, its RELEASE_MEM skipped", run_block, rec_block },
	{ "block-int", "the same with the RELEASE_MEM run: an interrupt with a context id", run_block, rec_block },
	{ "full", "operation 3, a write, operation 2: every word", run_full, rec_full },
	{ "op3-op2-nocc", "operations 3 and 2 without the label block and without CONTEXT_CONTROL", run_op3_op2,
	  rec_op3_op2_nocc },
	{ "full-nocc", "operation 3, a write, operation 2: every word but CONTEXT_CONTROL's", run_full, rec_full_nocc },
	{ "push-2sub", "full-nocc's operation 3 in one submission, the system's preamble and operation 2 in the next",
	  run_2sub, rec_2sub_a },
};
#define N_CASES (sizeof k_cases / sizeof k_cases[0])

static void print_ib(const uint32_t *p, int ndw)
{
	for (int i = 0; i < ndw; i++)
		printf("%s%08x%s", i % 8 ? " " : "[pm4]   ", p[i], i % 8 == 7 || i == ndw - 1 ? "\n" : "");
}

/* --words: the case recorded with no device, into plain memory at made-up addresses (the IB at
 * 0x100000000, the pair list 0x100001000, the reads 0x100002000, the label 0x100003000, the fence
 * 0x100004000), for the offline check (Makefile "check"): the case "full" must hold the console's
 * sizes, operation 3 in 32 dwords and operation 2 in 27 (research/libSceAgc-spec/context-state-op-and-board.md: 128 and 108
 * bytes), else exit 3. */
static int words_only(const struct probe_case *pc)
{
	static uint32_t ib_mem[1024], list_mem[16];
	struct ariel_alloc ibm = { 0 }, fence = { 0 };
	ibm.cpu = ib_mem;
	ibm.va = 0x100000000ull;
	ibm.size = sizeof ib_mem;
	list.cpu = list_mem;
	list.va = 0x100001000ull;
	out.va = 0x100002000ull;
	label.va = 0x100003000ull;
	fence.va = 0x100004000ull;
	ariel_cmd_begin(&cb, &ibm);
	open_ib();
	rec_control();
	pc->record();
	bool two = pc->record == rec_2sub_a;
	if (!two)
		open_ib();
	ariel_cmd_signal(&cb, fence.va, 1);
	int ndw = ariel_cmd_end(&cb, PM4_GFX_IB_PAD_DW);
	if (ndw < 0)
		return 1;
	printf("[case] %s: %s\n[pm4] IB: %d dwords, %u register reads\n", pc->name, pc->what, ndw, n_rd);
	print_ib(ib_mem, ndw);
	if (two) {
		/* the second submission; the device facts are the board's report (24 CUs, 2 SEs, 2 SAs per
		 * SE); num_rb only shapes cache-policy words here, offline record only */
		static uint32_t ib2_mem[1024];
		struct ariel_alloc ib2 = { 0 };
		struct ariel_gfx_device g = { .num_se = 2, .sa_per_se = 2, .num_cu = 24, .min_good_cu_per_sa = 6,
					      .num_rb = 4, .pc_lines = 1024 };
		ib2.cpu = ib2_mem;
		ib2.va = 0x100010000ull;
		ib2.size = sizeof ib2_mem;
		ariel_cmd_begin(&cb, &ib2);
		if (!rec_2sub_b(&g))
			return 1;
		open_ib();
		ariel_cmd_signal(&cb, fence.va, 2);
		ndw = ariel_cmd_end(&cb, PM4_GFX_IB_PAD_DW);
		if (ndw < 0)
			return 1;
		printf("[pm4] IB 2: %d dwords, %u register reads in all\n", ndw, n_rd);
		bool ok = n_rd == 6u && ib2_mem[0] == PM4_PKT3(PM4_OP_CONTEXT_CONTROL, 1) &&
			  ib2_mem[3] == PM4_PKT3(PM4_OP_CLEAR_STATE, 0) && ib2_mem[4] == 0u;
		printf("[%s] IB 2 opens with the system's preamble (CONTEXT_CONTROL, CLEAR_STATE 0); 6 reads in all\n",
		       ok ? "ok" : "ERROR");
		return ok ? 0 : 3;
	}
	if (pc->record == rec_full_nocc) {
		/* the console's sizes less one CONTEXT_CONTROL each (PKT3 header + 2 dwords) */
		bool ok = g_op3_dw == 29u && g_op2_dw == 24u;
		printf("[%s] without CONTEXT_CONTROL: operation 3 in %u dwords (32 - 3), operation 2 in %u (27 - 3)\n",
		       ok ? "ok" : "ERROR", g_op3_dw, g_op2_dw);
		return ok ? 0 : 3;
	}
	if (pc->record != rec_full)
		return 0;
	bool ok = g_op3_dw == 32u && g_op2_dw == 27u;
	printf("[%s] operation 3 in %u dwords (the console's 32), operation 2 in %u (27)\n", ok ? "ok" : "ERROR", g_op3_dw,
	       g_op2_dw);
	return ok ? 0 : 3;
}

int main(int argc, char **argv)
{
	const struct probe_case *pc = NULL;
	bool words = argc == 3 && !strcmp(argv[1], "--words");
	for (unsigned i = 0; (argc == 2 || words) && i < N_CASES; i++)
		if (!strcmp(argv[argc - 1], k_cases[i].name))
			pc = &k_cases[i];
	if (!pc) {
		printf("usage: %s [--words] CASE\n  --words: no device; the IB's dwords with made-up addresses\n", argv[0]);
		for (unsigned i = 0; i < N_CASES; i++)
			printf("  %-14s %s\n", k_cases[i].name, k_cases[i].what);
		return 1;
	}
	if (words)
		return words_only(pc);

	int rc = 1;
	struct ariel_device d;
	struct ariel_heap upload = { 0 }, readback = { 0 };
	struct ariel_alloc ibm, fence;
	if (ariel_device_open(&d, NULL, true))
		return 1;
	ariel_device_print(&d);
	printf("[case] %s: %s\n", pc->name, pc->what);
	if (ariel_heap_create(&d, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD, 2 << 20, true) ||
	    ariel_heap_create(&d, &readback, "readback", ARIEL_HEAP_GTT_READBACK, 2 << 20, true))
		goto out;
	if (!ariel_heap_alloc(&upload, 4096, 256, &ibm) || !ariel_heap_alloc(&upload, 64, 64, &list) ||
	    !ariel_heap_alloc(&readback, 64, 64, &out) || !ariel_heap_alloc(&readback, 64, 64, &label) ||
	    !ariel_heap_alloc(&readback, 64, 64, &fence)) {
		fprintf(stderr, "[error] heap too small\n");
		goto out;
	}
	volatile uint32_t *o = out.cpu, *l = label.cpu, *f = fence.cpu;
	for (unsigned i = 0; i < 16; i++)
		o[i] = UNSET;
	/* the library's label as it initialises it: {0, 1}; block-int starts from {1, 0} */
	bool pushed = !strcmp(pc->name, "block-int");
	l[0] = pushed ? 1u : 0u;
	l[1] = pushed ? 0u : 1u;
	f[0] = 0;

	bool two = pc->record == rec_2sub_a;
	struct ariel_gfx_device g;
	struct ariel_alloc ib2;
	if (two && (ariel_gfx_device_init(&g, &d) || !ariel_heap_alloc(&upload, 4096, 256, &ib2))) {
		fprintf(stderr, "[error] the second submission's device facts or IB\n");
		goto out;
	}
	ariel_cmd_begin(&cb, &ibm);
	open_ib();
	rec_control();
	pc->record();
	if (!two)
		open_ib();                      /* the enables and the context back, whatever the case left */
	ariel_cmd_signal(&cb, fence.va, 1);
	int ndw = ariel_cmd_end(&cb, d.ib_pad_dw);
	if (ndw < 0) {
		fprintf(stderr, "[error] command buffer overflow while recording\n");
		goto out;
	}
	printf("[pm4] IB: %d dwords, %u register reads\n", ndw, n_rd);
	print_ib(ibm.cpu, ndw);
	fflush(stdout);

	uint64_t seq, t0 = ariel_now_ns();
	if (ariel_submit_gfx(&d, cb.va, (unsigned)ndw, NULL, &seq))
		goto out;
	int wr = ariel_wait_gfx(&d, seq, TIMEOUT_NS);
	printf("[time] submit -> fence: %.3f ms (r=%d), user fence word %u\n", (ariel_now_ns() - t0) / 1e6, wr, f[0]);
	if (two && !wr) {
		/* the second submission: the system's preamble, then operation 2, then the IB's closing words */
		ariel_cmd_begin(&cb, &ib2);
		if (!rec_2sub_b(&g)) {
			fprintf(stderr, "[error] the system's preamble was not written\n");
			goto out;
		}
		open_ib();
		ariel_cmd_signal(&cb, fence.va, 2);
		ndw = ariel_cmd_end(&cb, d.ib_pad_dw);
		if (ndw < 0) {
			fprintf(stderr, "[error] command buffer overflow while recording IB 2\n");
			goto out;
		}
		printf("[pm4] IB 2: %d dwords (the system's preamble first), %u register reads in all\n", ndw, n_rd);
		fflush(stdout);
		t0 = ariel_now_ns();
		if (ariel_submit_gfx(&d, cb.va, (unsigned)ndw, NULL, &seq))
			goto out;
		wr = ariel_wait_gfx(&d, seq, TIMEOUT_NS);
		printf("[time] submission 2 -> fence: %.3f ms (r=%d), user fence word %u\n", (ariel_now_ns() - t0) / 1e6, wr,
		       f[0]);
	}
	printf("[out] reads:");
	for (unsigned i = 0; i < n_rd; i++)
		printf(" %#x", o[i]);
	printf("; label {%#x, %#x}\n", l[0], l[1]);
	if (wr) {
		fprintf(stderr, "[ERROR] the fence did not signal in %.0f s (r=%d): the ring hung at a packet of this case. "
			"Read the kernel log (ring gfx timeout, reset) before anything else runs.\n", TIMEOUT_NS / 1e9, wr);
		rc = 2;
		goto out;
	}
	rc = control_ok(o);
	if (!rc)
		rc = pc->run(o, l);
	printf("[%s] %s\n", rc == 0 ? "ok" : rc == 3 ? "answer: no" : "ERROR", pc->name);
out:
	ariel_heap_destroy(&readback);
	ariel_heap_destroy(&upload);
	ariel_device_close(&d);
	printf("[end] exit code %d\n", rc);
	return rc;
}
