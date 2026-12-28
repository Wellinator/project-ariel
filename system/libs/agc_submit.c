// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceAgcDriver: the submission of a title's command buffer
 * (sdk/PROPOSAL-agc-runtime.md, option 2A; research/libSceAgcDriver-spec.md).
 *
 * sceAgcDriverSubmitDcb(packet): packet = { u32 *addr; u32 dw_num; u8 flags; u8 reserved[3] }
 * (AnyPS5 6c1efc7 SceTypes.hpp:2429, Submit/src/Dcb.cpp; Kyty 4733b7e Graphics.cpp the same).
 * Title A's wrapper (eboot.bin+0x3a5350) answers 0x8a6c0020 itself for more than 0xfffff dwords,
 * 0 for none, sends queue 1 to sceAgcDriverAgrSubmitDcb, and fills flags with 0.
 *
 * The buffer is walked and checked when the title hands it over: every word is a type-3 packet
 * that fits in the buffer, with an opcode Ariel's
 * libSceAgc writes; every address a packet hands the GPU is not 0 (the fence's addresses are
 * patched after the packets are written) and is GPU-visible at its own address (direct memory, or a
 * flexible mapping with the GPU bits); the register arrays of LOAD_*_REG_INDEX are read here, when
 * the title gives the buffer away, and every offset must lie in its register space (gfx10.json); a
 * flip names an open port. A census of the packets is printed for the first buffers.
 *
 * A jump (sceAgcDcbJump's INDIRECT_BUFFER) is followed here, on the CPU, as AnyPS5 does
 * (sdk/PROPOSAL-dcb-jump.md 1B, 2A, 3A): its target is walked with the same checks and the CP's
 * state carried, and the packet itself never reaches the GPU. The walk gives the title's runs as
 * pieces in the order the CP would read them (a chain ends its buffer at the packet; a call
 * resumes past it), each piece one IB of the submission. On the console the CP reads the target
 * when it gets there; here it is read when the title submits (docs/PS5-ALIGNMENT.md).
 *
 * Then it is carried out (sdk/PROPOSAL-title-submit.md 2A, as carried out): the walk cuts the
 * pieces at each flip and each rendering wait (Ariel's private NOPs, left out) and after each
 * RELEASE_MEM that asks for an interrupt (INT_SEL not 0 and not 3), and the buffer goes on a
 * queue; the call returns. One worker thread takes the buffers in order and makes each one ONE
 * amdgpu submission of several IBs: the system's preamble (CLEAR_STATE, RADV's GFX10 preamble
 * and the title's tessellation rings, 1A), then the title's
 * runs where they lie, each cut followed by a mark (an IB of the system's: an end-of-pipe release
 * that writes a label once the work before it is done); as many cuts as the title writes ("A job past
 * the kernel's IB limit" below). One submission and not one per run: the
 * title's register state must carry from one run to the next, and between two submissions another
 * process (the desktop) may use the ring, and a second preamble would clear it. When a mark's label
 * arrives the worker carries out the cut: the flip through sceVideoOutSubmitFlip's checks and queue
 * (ariel_videoout_submit_flip_gpu, which also carries the frame's GPU time; the registered buffer
 * among the checks), or the interrupt's event (queue 0: AnyPS5 6c1efc7
 * Submit/src/Dcb.cpp:154 submits a DCB on queue 0; agc_driver.c ariel_agc_eop_interrupt). A
 * rendering wait is followed by a gate instead of a mark (an IB of the system's that holds the CP
 * until the CPU writes its label): the worker, taking the cuts in order, opens it once the display
 * buffer is neither on the screen nor in a flip not yet shown (PROPOSAL-agc-runtime.md 2A). A cut,
 * a gate not opened or the submission's fence not reached within 2 s stops the run (an unopened
 * gate is opened first, so the GPU is not left waiting; the kernel's messages are in the bench's
 * dmesg capture).
 *
 * ARIEL_SUBMIT_TRACE=1 (a diagnosis, not the console's way): every packet of the title's runs is an
 * IB of its own, after a trace IB that writes the packet's dword offset + 1 to a label when the
 * CP reaches it, and each DISPATCH_DIRECT is followed by one that waits for it first
 * (CS_PARTIAL_FLUSH) and writes its offset + 1 with bit 31. When a cut is not reached, the label
 * names the packet the CP stopped at, or the last dispatch that finished. The first traced
 * buffer's packets are listed.
 *
 * A wait on memory in a buffer's opening (sdk/PROPOSAL-compute-queue/amendment-2.md, amendment 2, W-A,
 * W2-a, W3, W4-a; approved 2026-11-24) is carried out on the CPU by the queue's worker: the walk cuts
 * the buffer there and leaves the packet out; the worker submits what precedes it as one job, polls
 * the label until the wait holds, then submits what follows. See "The waits carried on the CPU"
 * below.
 *
 * ARIEL_DIAG_HTILE=off (a diagnosis, not the console's way; title B's solid squares, TODO): clears
 * DB_Z_INFO.TILE_SURFACE_ENABLE (bit 29, gfx10.json) in every register array of
 * LOAD_CONTEXT_REG_INDEX and every SET_CONTEXT_REG that writes DB_Z_INFO, in the title's own
 * memory, when the title hands the buffer over (the GPU reads the array later): the DB neither
 * reads nor writes HTILE. Any other value stops the run. The "pipe-aligned" variant is retired:
 * the system now writes the internal register defaults of the title's sceAgcInit version after
 * its preamble, DB_HTILE_SURFACE 0x00040000 among them (sdk/PROPOSAL-htile-surface.md 2B, 3A).
 */
#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include "ariel/cmdbuf.h"
#include "ariel/compute.h"
#include "ariel/draw.h"
#include "agc_defaults.h"
#include "agc_private.h"
#include "frame_ring.h"
#include "mem_peek.h"
#include "process.h"

struct agc_submit_packet {
	uint32_t *addr;
	uint32_t dw_num;
	uint8_t flags;
	uint8_t reserved[3];
};
_Static_assert(sizeof(struct agc_submit_packet) == 16, "AnyPS5 Packet");

/* opcodes ([K-NVD] PACKET3_*, the PAL names for the two nvd.h lacks) */
#define OP_NOP                     0x10u
#define OP_DISPATCH_DIRECT         0x15u
#define OP_DRAW_INDEX_2            0x27u
#define OP_DRAW_INDEX_AUTO         0x2du
#define OP_NUM_INSTANCES           0x2fu
#define OP_WRITE_DATA              0x37u
#define OP_WAIT_REG_MEM            0x3cu
#define OP_EVENT_WRITE             0x46u
#define OP_RELEASE_MEM             0x49u
#define OP_ACQUIRE_MEM             0x58u
#define OP_LOAD_SH_REG_INDEX       0x63u
#define OP_LOAD_UCONFIG_REG_INDEX  0x64u
#define OP_SET_SH_REG              0x76u
#define OP_SET_UCONFIG_REG         0x79u
#define OP_SET_UCONFIG_REG_INDEX   0x7au
#define OP_WAIT_REG_MEM64          0x93u     /* PAL gfx9_plus_merged_*_pm4_packets.h */
#define OP_LOAD_CONTEXT_REG_INDEX  0x9fu
/* libSceAgc batch 1a, mesa sid.h PKT3_* (agc_cb.c PM4_OP_*_AGC) */
#define OP_SET_BASE                0x11u
#define OP_CLEAR_STATE             0x12u
#define OP_INDEX_BUFFER_SIZE       0x13u
#define OP_DISPATCH_INDIRECT       0x16u
#define OP_SET_PREDICATION         0x20u
#define OP_COND_EXEC               0x22u
#define OP_DRAW_INDIRECT           0x24u
#define OP_DRAW_INDEX_INDIRECT     0x25u
#define OP_INDEX_BASE              0x26u
#define OP_ATOMIC_MEM              0x1eu     /* class A step 2 (agc_cb.c PM4_OP_ATOMIC_MEM_AGC) */
#define OP_MEM_SEMAPHORE           0x39u
#define OP_CONTEXT_CONTROL         0x28u
#define OP_DRAW_INDIRECT_MULTI     0x2cu
#define OP_DRAW_INDEX_OFFSET_2     0x35u
#define OP_DRAW_INDEX_INDIRECT_MULTI 0x38u
#define OP_DRAW_INDEX_MULTI_INST   0x3au     /* the console's opcode (agc_cb.c), not in mesa for gfx10 */
#define OP_INDIRECT_BUFFER         0x3fu
#define OP_PFP_SYNC_ME             0x42u
#define OP_DMA_DATA                0x50u
/* libSceAgc lot 12b, mesa sid.h PKT3_* (agc_cb.c PM4_OP_*_AGC) */
#define OP_COPY_DATA               0x40u
#define OP_COND_WRITE              0x45u
#define OP_REWIND                  0x59u
#define OP_SET_CONTEXT_REG         0x69u
#define NOP_PAD                   0xffff1000u
#define VGT_INDEX_TYPE_UC          0x243u    /* gfx10.json VGT_INDEX_TYPE 0x3088c, uconfig dword */
#define UC_GE_CNTL                 0x25bu    /* gfx10.json GE_CNTL 0x3096c, uconfig dword */

/* a cut: what the worker does once the GPU is past the piece before it (struct piece); `end` is its
 * dword in the buffer it lies in (for the log) */
struct cut {
	uint32_t end;
	uint64_t where;                 /* the jump target it lies in (0: the buffer handed over), for the log */
	bool flip, wait;                /* a flip, a rendering wait, or (neither) an interrupt release */
	bool decompress;                /* a flip of a DCC display buffer: the decompress pass first */
	struct agc_target target;       /* its color target */
	uint32_t handle, mode;          /* the flip's */
	int32_t index;
	int64_t arg;
	uint32_t context;               /* the interrupt release's dword 7 */
	/* a wait on memory in the buffer's opening, carried out on the CPU by the queue's worker
	 * (amendment 2, W-A): no mark, the pieces before it are one job, those after it the next */
	bool hold;
	struct agc_memwait mw;
};

/*
 * The title's runs in the order the CP would read them (sdk/PROPOSAL-dcb-jump.md 1B): a piece of
 * a buffer, then cut `cut` (-1: none). A buffer without a jump gives its runs between cuts; a
 * jump ends the piece before it, its target's pieces follow, and after an unchained one (a call)
 * the parent's piece resumes past the packet. Each piece is one IB of the submission.
 */
#define AGC_SMALL_PIECES 64                     /* kept without an allocation; past them the heap table
						 * grows (no bound: a run is at least one packet, and
						 * JUMP_BUDGET bounds the dwords reached by jumps) */
#define JUMP_BUDGET     (1u << 20)      /* dwords followed through jumps per buffer: a loop stops */
#define JUMP_DEPTH      8               /* nested calls (AnyPS5 has no limit; the CP's is not read) */
struct piece {
	uint64_t va;
	uint32_t dw;
	int cut;
};

/*
 * A tessellated draw a walked graphics buffer holds (tess_draw below), kept for the report of a
 * buffer that does not finish (print_tess): where it lies (its dword in the buffer handed over,
 * or in the jump target at `where`) and the state the walk's log line prints. The first
 * AGC_MAX_TESS of a buffer are kept; the rest only counted (the report says how many).
 *
 * The lists live in a side table of TESS_LISTS lists, not in the census (the title's stack in
 * submit()) nor in each job (the compute queues' jobs never hold one): a graphics buffer takes a
 * list at its first tessellated draw, its walk fills it, its job carries the list's number from
 * the hand-over (enqueue) and gives it back when the worker is done with it (worker); a walk the
 * tests make without a hand-over gives it back at its end. A list is held by at most one walk or
 * job, so it is read and written without a lock; the table's bit mask is atomic. Held at once: at
 * most QUEUE_LEN queued graphics buffers (the running one included) plus one for each title thread
 * in submit() between its walk and its hand-over, those blocked in enqueue on a full queue
 * included: QUEUE_LEN plus the concurrent submitters, which nothing bounds. TESS_LISTS is twice
 * QUEUE_LEN: 8 submitters at once with tessellated draws and a full queue before a list is missed.
 * With none free the draws are counted and the report says that none were kept.
 */
#define AGC_MAX_TESS    32
#define TESS_LISTS      16
struct tess_read {                      /* an indirect draw's memory, read for a report (tess_read_now) */
	bool count_ok, args_ok;
	uint32_t count, args[5];
};
struct agc_tess {
	unsigned n;                     /* its number in the run (the walk's log line's) */
	uint32_t at, word, stages, ls_hs_config, tf_param, ring_size;
	bool ls_hs_config_set, tf_param_set;
	uint64_t where, ls, hs, ring;
	unsigned cut;                   /* the buffer's cuts walked before it: it lies before cut `cut` */
	uint32_t top;                   /* in a jump target: the dword of the jump in the buffer handed over
					 * that leads there (a chain or a call). A draw in a call made from
					 * a chained target names the chain: only the first jump out of the
					 * buffer handed over is kept */
	/* research/libSceAgc-tessellation-gfx10-state.md's ranked causes: the state they name, as the
	 * buffer wrote it (bit k of `set`: k_tess_regs[k] written) */
	uint32_t reg[6], set;
	/* a DRAW_INDEX_INDIRECT_MULTI / DRAW_INDIRECT_MULTI: its packet's fields, and what memory held
	 * at walk time (the count when it is read from memory, the first draw's arguments), read only
	 * for the run's first tessellated draw (walk_read): no read on the submit thread otherwise */
	bool multi, walk_read;
	uint32_t offset, control, count, stride, nargs;
	uint64_t base, count_va;
	struct tess_read walk;
};
static struct agc_tess g_tess_lists[TESS_LISTS][AGC_MAX_TESS];

/*
 * The jumps (INDIRECT_BUFFER, a chain or a call) a walked graphics buffer holds, in the walk's
 * order, kept for the same report (print_jumps): where each lies (its dword in the buffer it lies
 * in, that buffer: 0 the one handed over, else a jump target), its target and size, and the cuts
 * walked before it, so a tessellated draw "at dword N of the jump target T" and a cut not reached
 * can be placed against each other (title D's tess7, 2026-12-09). The first AGC_MAX_JUMPS (the
 * pieces' bound: each jump ends a piece) are kept in the census and the job; the rest counted.
 */
#define AGC_MAX_JUMPS   64
struct agc_jump {
	uint64_t in, target;
	uint32_t at, size;
	unsigned cut;
	bool chain;
};

/*
 * The first tessellated draw's dump (tess_dump): the uconfig registers a graphics buffer writes,
 * with their values, kept only in a walk armed for it (a graphics walk before the run's first
 * tessellated draw); the context and SH spaces keep their values anyway
 * (cx_val, sh_val). The first AGC_MAX_UC distinct offsets kept, the writes to others counted.
 */
#define AGC_MAX_UC      64
struct agc_uc {
	uint32_t off, val;
};
static uint32_t g_tess_used;            /* bit i: list i held */

/* a free list's number + 1, or 0 when none is free */
static unsigned tess_list_take(void)
{
	uint32_t u = __atomic_load_n(&g_tess_used, __ATOMIC_ACQUIRE);
	while (u != (1u << TESS_LISTS) - 1u) {
		unsigned i = (unsigned)__builtin_ctz(~u);
		if (__atomic_compare_exchange_n(&g_tess_used, &u, u | 1u << i, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
			return i + 1u;
	}
	return 0;
}

static void tess_list_put(unsigned l)
{
	if (l)
		__atomic_and_fetch(&g_tess_used, ~(1u << (l - 1u)), __ATOMIC_RELEASE);
}

/* for the tests: takes n lists as walks in flight would (the full table's report); the lists taken */
unsigned ariel_agc_submit_tess_lists_hold(unsigned n)
{
	unsigned got = 0;
	while (got < n && tess_list_take())
		got++;
	return got;
}

struct census {
	unsigned packets, by_op[256], flips, waits, interrupts, userptr;
	/* the buffer's cuts: the first AGC_SMALL_CUTS in cut_small (the census lies on the title's stack
	 * in submit()), all of them in cut_heap (cut_cap of them, grown by doubling) once there are more;
	 * census_cuts() gives the table in use, enqueue() hands the heap one to the job, census_free()
	 * lets go of it otherwise */
	unsigned ncuts, cut_cap;
	struct cut cut_small[AGC_SMALL_CUTS];
	struct cut *cut_heap;
	uint64_t index_bytes;
	uint8_t cx[0x400], sh[0x400], uc[0x4000];    /* the registers the buffer writes (dword offsets) */
	uint32_t cx_val[0x400];                       /* the last value of each context register written */
	uint32_t sh_val[0x400];                       /* the last value of each SH register written */
	unsigned shaders, shaders_userptr;
	uint64_t shader_va[16];
	uint32_t shader_at[16], shader_reg[16];
	int htile_diag;                 /* ariel_agc_diag_htile() when the walk began */
	unsigned htile_cleared;         /* "off": DB_Z_INFO values whose TILE_SURFACE_ENABLE was cleared */
	uint32_t queue;                 /* 0 graphics (SubmitDcb), 0x20..0x58 a compute queue (SubmitAcb) */
	unsigned memwaits;              /* its WAIT_REG_MEMs on memory left on the GPU; the first AGC_MAX_WAITS kept */
	struct agc_memwait wait[AGC_MAX_WAITS];
	/* amendment 2 (W-A, W2-a, W3): whether a packet that sets or uses register state was seen (the
	 * buffer's opening is over), whether the walk cuts at a wait in the opening (the tests' control
	 * turns it off), the waits so cut, and the waits left on the GPU by kind (GW_*) */
	bool state, cut_waits;
	unsigned cpu_waits, gpu_waits[4];
	unsigned copies;                /* the buffer's COPY_DATAs into memory; the first AGC_MAX_COPIES kept */
	struct agc_copy copy[AGC_MAX_COPIES];
	unsigned writes, writes_lost, stamps;   /* the locations it writes (at most AGC_MAX_WRITES kept), the
						 * writes to locations past those, its timestamps */
	struct agc_write write[AGC_MAX_WRITES];
	/* the buffer's pieces, as its cuts: the first AGC_SMALL_PIECES in piece_small (the stack), all of
	 * them in piece_heap (piece_cap) once there are more */
	unsigned npieces, piece_cap;
	struct piece piece_small[AGC_SMALL_PIECES];
	struct piece *piece_heap;
	const uint32_t *start;          /* where the piece being walked began */
	uint64_t where;                 /* the jump target being walked (0: the buffer handed over) */
	unsigned jumps, followed;       /* jumps followed, and their targets' dwords */
	/* the CP's state as the walk goes, carried through jumps as the CP carries it */
	bool decompressed;              /* a flip with the decompress pass seen: no draw may follow */
	unsigned index_size;            /* bytes per index: VGT_INDEX_TYPE 0 (16-bit) until the title sets it */
	/* SET_BASE base index 1, one per SHADER_TYPE (header bit 1): [1] compute, read by the gfx ring's
	 * DISPATCH_INDIRECT whatever its own header bit (board run 20261218-165803-compute-setbase,
	 * measured); [0] graphics, taken for the indirect draws (implied by that run, not measured);
	 * INDEX_BASE */
	uint64_t indirect_base[2], index_base;
	/* sceAgcDcbContextStateOp_0100's S block ("The context-state operations" below): where its
	 * RELEASE_MEM must lie (right after its COND_EXEC on the library's label), whether that
	 * COND_EXEC was on the push half (dword 0), and the CPU model of the label: pushed = {1, 0} */
	const uint32_t *s_release;
	bool s_push, ctx_pushed;
	/* sdk/PROPOSAL-flat-slot.md, the 3A stop's log: the packet that last set SPI_SHADER_PGM_LO_PS */
	struct agc_flat_draw ps_lo;
	unsigned ntess;                 /* its tessellated draws; the first AGC_MAX_TESS kept */
	unsigned tess_list;             /* where: g_tess_lists[tess_list - 1] (0: none) */
	unsigned njumps;                /* a graphics buffer's jumps (print_jumps); the first AGC_MAX_JUMPS kept */
	struct agc_jump jump[AGC_MAX_JUMPS];
	uint32_t top_jump;              /* while in a jump target: the dword of the jump in the buffer handed
					 * over that leads there */
	bool tess_watch;                /* armed for the first tessellated draw's dump: the uconfig values kept */
	bool ge_cntl_set;               /* GE_CNTL (uconfig 0x25b), the tessellated draws' lines */
	uint32_t ge_cntl;
	unsigned nuc, uc_lost;
	struct agc_uc uc_val[AGC_MAX_UC];
	bool nop_work;                  /* ARIEL_AGC_NOP_WORK, a diagnosis: see nop_work() */
	bool predicating;               /* the last SET_PREDICATION set one (read under nop_work only) */
	unsigned nops[2];               /* the draws [0] and dispatches [1] it made NOPs */
	uint32_t *accepted;             /* nop_work_accept(), the job's from enqueue on */
};

/*
 * The context-state operations (sceAgcDcbContextStateOp_0100, agc_cb.c; sdk/PROPOSAL-context-state.md
 * C-A). Their packets name the library's own memory (agc_private.h struct agc_ctx_mem), which is
 * the system's and not the title's: those exact addresses are taken here, in exactly the packets
 * the operations write, and nowhere else:
 *   - COND_EXEC of 8 dwords on the label's dword 0 or 4 (S's first packet);
 *   - the RELEASE_MEM right after it with INT_SEL 4 and context (dword 7 [27:0]) 0x08100000 + op
 *     (1 or 3 after the dword-0 COND_EXEC, 2 after the dword-4 one): S's interrupt. It is NOT a cut
 *     and no event reaches the title: on the console it reaches the driver, which the label
 *     raises only for a push inside a push or a pop with no push (the CP runs it only when the
 *     label already holds the state S sets: research/libSceAgc-spec/context-state-op-and-board.md).
 *     The walk keeps the label's model across the graphics buffers it walks, in the order the title
 *     hands them over, and stops where the CP would raise it (Ariel has no driver to deliver it to);
 *   - ATOMIC_MEM in a graphics buffer only in S's form (9 dwords, 0x40000267, the label, source 1
 *     or 0x100000000, compare 0, interval 6): it moves the model (1: pushed, 0x100000000: popped);
 *   - LOAD_CONTEXT_REG_INDEX on the list with its count (R): the pairs read from the system's
 *     CPU mapping, not at the GPU address.
 * CLEAR_STATE passes with cmd [3:0] 0-3 (clear, push, pop, push and clear: mesa
 * cp_pm4_table_data_gfx11.json pfp CLEAR_STATE); CONTEXT_CONTROL stops when it updates the shadow
 * enables (dword 2 bit 31) to any enable set: 0 0x80018001 from a user IB froze the BC-250
 * (docs/BOARD-FACTS/hardware-ngg-cp-shaders.md, "The context-state packets", case cc).
 */
static pthread_mutex_t g_ctx_lock = PTHREAD_MUTEX_INITIALIZER;
static bool g_ctx_pushed;               /* the label's model after the last graphics buffer walked */

static const struct agc_ctx_mem *ctx_mem(void)
{
	return __atomic_load_n(&ariel_agc_ctx.ready, __ATOMIC_ACQUIRE) ? &ariel_agc_ctx : NULL;
}

#define CX_DB_Z_INFO          0x10u     /* R_DB_Z_INFO 0x28040, dword offset in the context space */
#define Z_INFO_TILE_SURFACE   (1u << 29)        /* DB_Z_INFO_TILE_SURFACE_ENABLE (sdk draw.h) */

int ariel_agc_diag_htile(void)
{
	const char *s = getenv("ARIEL_DIAG_HTILE");
	if (!s || !*s)
		return AGC_DIAG_HTILE_NONE;
	if (!strcmp(s, "off"))
		return AGC_DIAG_HTILE_OFF;
	ariel_stop("ARIEL_DIAG_HTILE: \"off\" is the only value (\"pipe-aligned\" is retired: the system writes "
		   "the internal register defaults after its preamble)\n");
	return AGC_DIAG_HTILE_NONE;
}

/* The shader programs a buffer points the GPU at: PGM_LO / PGM_HI pairs of the SH space (dword
 * offsets from 0xB000, gfx10.json: SPI_SHADER_PGM_LO_PS 0xB020, _VS 0xB120, _GS 0xB220, _ES
 * 0xB320, _HS 0xB420, _LS 0xB520, COMPUTE_PGM_LO 0xB830; each HI the next register). The code is
 * at (HI << 40 | LO << 8). */
static const uint32_t k_pgm_lo[] = { 0x8, 0x48, 0x88, 0xc8, 0x108, 0x148, 0x20c };
#define SH_PGM_LO_PS  0x8u     /* SPI_SHADER_PGM_LO_PS 0xB020 (gfx10.json), its HI the next */

static void wrote(struct census *c, uint32_t op, uint32_t off, uint32_t value)
{
	if ((op == OP_LOAD_CONTEXT_REG_INDEX || op == OP_SET_CONTEXT_REG) && off < 0x400u)
		c->cx[off] = 1, c->cx_val[off] = value;
	else if ((op == OP_LOAD_SH_REG_INDEX || op == OP_SET_SH_REG) && off < 0x400u)
		c->sh[off] = 1, c->sh_val[off] = value;
	else if ((op == OP_LOAD_UCONFIG_REG_INDEX || op == OP_SET_UCONFIG_REG || op == OP_SET_UCONFIG_REG_INDEX) &&
		 off < 0x4000u) {
		c->uc[off] = 1;
		if (off == UC_GE_CNTL)
			c->ge_cntl_set = true, c->ge_cntl = value;
		if (c->tess_watch) {            /* the first tessellated draw's dump only */
			unsigned k = 0;
			while (k < c->nuc && c->uc_val[k].off != off)
				k++;
			if (k < c->nuc)
				c->uc_val[k].val = value;
			else if (c->nuc < AGC_MAX_UC)
				c->uc_val[c->nuc++] = (struct agc_uc){ off, value };
			else
				c->uc_lost++;
		}
	}
}

/* the offsets written in one space, as base + n ranges, into the run's log */
static void print_space(const char *name, const uint8_t *set, uint32_t n, uint32_t base)
{
	char line[2048];
	unsigned count = 0;
	int len = snprintf(line, sizeof line, "[agcdriver] SubmitDcb: %s registers written:", name);
	for (uint32_t i = 0; i < n; i++) {
		if (!set[i])
			continue;
		uint32_t j = i;
		while (j + 1 < n && set[j + 1])
			j++;
		count += j - i + 1;
		if (len < (int)sizeof line - 32)
			len += j > i ? snprintf(line + len, sizeof line - len, " %#x-%#x", base + i * 4, base + j * 4)
				     : snprintf(line + len, sizeof line - len, " %#x", base + i * 4);
		i = j;
	}
	printf("%s (%u)\n", line, count);
}

/*
 * What the pending buffers would write (the stop's report, ariel_agc_submit_report_pending): each
 * distinct location a buffer writes, kept once with its last write (a label is written again and
 * again; the last value is the one a wait elsewhere looks for), at most AGC_MAX_WRITES locations,
 * a write to any other counted in writes_lost. AGC_WRITES_MUTATION=1 (test_agc_submit_m1): the
 * first write kept instead, the test's control.
 */
static void note_write(struct census *c, uint32_t at, uint8_t kind, uint64_t va, uint8_t bytes, bool known,
		       uint64_t value, uint8_t op, uint32_t ctl0, uint32_t ctl1)
{
	for (unsigned k = 0; k < c->writes; k++) {
		struct agc_write *w = &c->write[k];
		if (w->va != va)
			continue;
		w->count++;
#if AGC_WRITES_MUTATION != 1
		*w = (struct agc_write){ va, value, at, w->count, kind, bytes, op, known, { ctl0, ctl1 } };
#endif
		return;
	}
	if (c->writes < AGC_MAX_WRITES)
		c->write[c->writes++] = (struct agc_write){ va, value, at, 1, kind, bytes, op, known, { ctl0, ctl1 } };
	else
		c->writes_lost++;
}

#ifndef AGC_WAITOP_MUTATION
#define AGC_WAITOP_MUTATION 0   /* 1 (test_agc_submit_m45): a wait with operation bits does not stop */
#endif

static void bad(const struct census *c, const char *why, uint32_t at, uint32_t word)
{
	char msg[384], in[64] = "";
	if (c->where)
		snprintf(in, sizeof in, " of the jump target %#" PRIx64, c->where);
	if (c->queue)
		snprintf(msg, sizeof msg, "sceAgcDriverSubmitAcb (queue %#x): %s (dword %u%s, %#x)\n", c->queue, why, at,
			 in, word);
	else
		snprintf(msg, sizeof msg, "sceAgcDriverSubmitDcb: %s (dword %u%s, %#x)\n", why, at, in, word);
	ariel_stop(msg);
}

/*
 * A WAIT_REG_MEM or WAIT_REG_MEM64 (w, at dword `at`) whose OPERATION is not 0 stops the run by name
 * (research/clean-room/av-agc/decisions.md, "Decided 2026-12-22"; it replaces amendment 2's W3, which left it on
 * the GPU). AMD PAL's gfx9_plus_merged PM4 headers list 1 on the ME and 2 on the PFP as undefined, and 1
 * on the PFP as a write, wait, write on registers, whose address dwords can be register offsets: it may
 * hang the GPU, and none was measured on gfx1013. The known titles pass 0.
 */
static void wait_operation_stop(const struct census *c, uint32_t at, const uint32_t *w, uint32_t operation,
				uint32_t space)
{
	static const char *const engines[4] = { "the ME", "the PFP", "engine 2", "engine 3" };
	char why[224];
	snprintf(why, sizeof why, "a WAIT_REG_MEM with operation %u on %s, address %#" PRIx64 "%s: only operation 0 is "
		 "known on this GPU", operation, c->queue ? "the MEC" : engines[(w[1] >> 8) & 3u],
		 (uint64_t)w[2] | (uint64_t)w[3] << 32, space == 1u ? "" : " (not memory: register offsets)");
	bad(c, why, at, w[1]);
}

/* ariel_gpu_range's answer k for [va, va + len) (gpu() below): the stop, or a range in userptr memory
 * counted */
static void gpu_answer(struct census *c, uint64_t va, uint64_t len, int k, const char *what, uint32_t at,
		       uint32_t word)
{
	char why[160];
	if (!k) {
		snprintf(why, sizeof why, "%s: [%#" PRIx64 ", +%#" PRIx64 ") not GPU-visible", what, va, len);
		bad(c, why, at, word);
	}
	if (k == 2)
		c->userptr++;
}

static void gpu(struct census *c, uint64_t va, uint64_t len, const char *what, uint32_t at, uint32_t word)
{
	if (!va) {
		char why[160];
		snprintf(why, sizeof why, "%s: address 0 (a fence address never patched?)", what);
		bad(c, why, at, word);
	}
	gpu_answer(c, va, len, ariel_gpu_range(va, len), what, at, word);
}

/*
 * A title's DB_SHADER_CONTROL with Z_ORDER RE_Z (sdk/PROPOSAL-db-shader-control-rez.md, 1A 2A 3A,
 * a temporary correction: why RE_Z works on the console and not here is not known). On the BC-250
 * a draw with Z_ORDER RE_Z and KILL_ENABLE (0x60) never finishes and the gfx ring reset fails
 * (title F, 2026-12-07 to 2026-12-11); with EARLY_Z_THEN_LATE_Z in its place the title runs.
 * DB_SHADER_CONTROL is context register 0x2880C (offset 0x203), Z_ORDER bits 5:4: LATE_Z 0,
 * EARLY_Z_THEN_LATE_Z 1, RE_Z 2, EARLY_Z_THEN_RE_Z 3 (Mesa src/amd/registers/gfx10.json). Mesa
 * never writes RE_Z: radv_shader.c:1974-1975 and si_state_shaders.cpp:1759 set
 * EARLY_Z_THEN_LATE_Z for a PS that kills. Both run the depth test again after the PS, so the
 * picture is expected to be the same (not compared on screen yet). Written in the title's memory,
 * where the GPU reads it, for every context write of a graphics buffer (a compute buffer's
 * context write stops the run before it). ARIEL_AGC_REZ=keep leaves the title's value (to look for
 * the cause; it freezes the board on title F).
 */
#ifndef AGC_REZ_MUTATION
#define AGC_REZ_MUTATION 0
#endif
#define CX_DB_SHADER_CONTROL 0x203u
#define DB_SHADER_Z_ORDER    0x30u
#define DB_SHADER_RE_Z       0x20u
#define DB_SHADER_EARLY_LATE 0x10u

unsigned ariel_agc_submit_check_rez;    /* for the tests: values changed since the process began */

static void rez_rule(uint32_t off, uint32_t *value)
{
	static int keep = -1;
	if (off != CX_DB_SHADER_CONTROL || (*value & DB_SHADER_Z_ORDER) != DB_SHADER_RE_Z)
		return;
	if (keep < 0) {
		const char *e = getenv("ARIEL_AGC_REZ");
		keep = e && !strcmp(e, "keep");
		if (keep)
			printf("[agc] ARIEL_AGC_REZ=keep (a diagnosis): a title's Z_ORDER RE_Z goes to the GPU as it is\n");
	}
	if (keep)
		return;
	uint32_t was = *value;
#if AGC_REZ_MUTATION != 1                /* control (make check, m37): the value left as it is */
	*value = (was & ~DB_SHADER_Z_ORDER) | DB_SHADER_EARLY_LATE;
#endif
	if (__atomic_add_fetch(&ariel_agc_submit_check_rez, 1u, __ATOMIC_RELAXED) == 1u)
		printf("[agc] DB_SHADER_CONTROL %#x: Z_ORDER RE_Z becomes EARLY_Z_THEN_LATE_Z (%#x), here and in every "
		       "later write (RE_Z freezes this GPU; sdk/PROPOSAL-db-shader-control-rez.md)\n", was, *value);
}

/* ARIEL_DIAG_HTILE on one context register the title writes, from an array or a SET_CONTEXT_REG
 * (both in the title's memory) */
static void htile_diag(struct census *c, uint32_t off, uint32_t *value)
{
	if (c->htile_diag == AGC_DIAG_HTILE_OFF && off == CX_DB_Z_INFO && (*value & Z_INFO_TILE_SURFACE)) {
		*value &= ~Z_INFO_TILE_SURFACE;         /* the diagnosis: the title's memory */
		c->htile_cleared++;
	}
	rez_rule(off, value);
}

/* the register arrays: offsets in their space (context, SH 0x400 dwords; uconfig 0x4000) */
static void load_regs(struct census *c, const uint32_t *w, uint32_t at, uint32_t space, const char *what)
{
	uint64_t va = (uint64_t)(w[1] & ~3u) | (uint64_t)w[2] << 32;
	uint32_t n = w[4] & 0x3fffu;
	uint32_t op = (w[0] >> 8) & 0xffu;
	if (!(w[3] & 0x80000000u))
		bad(c, "LOAD_*_REG_INDEX without OFFSET_AND_DATA (Ariel writes only that form)", at, w[3]);
	const struct agc_ctx_mem *m = ctx_mem();
	if (m && m->list_va && va == m->list_va) {
		/* R of a context-state operation: the library's list, in the system's memory */
		if (op != OP_LOAD_CONTEXT_REG_INDEX || n != (m->count & 0x3fffu) || c->queue)
			bad(c, "a LOAD_*_REG_INDEX on the library's defaults list that is not the context-state "
			    "operation's (context, its count, a graphics buffer)", at, w[4]);
		for (uint32_t i = 0; i < n; i++)
			wrote(c, op, m->list_cpu[2 * i], m->list_cpu[2 * i + 1]);
		return;
	}
	if (!n)
		return;
	gpu(c, va, (uint64_t)n * 8u, what, at, w[0]);
	uint32_t *pairs = (uint32_t *)(uintptr_t)va;
	for (uint32_t i = 0; i < n; i++) {
		if (pairs[2 * i] >= space) {
			char why[160];
			snprintf(why, sizeof why, "%s: pair %u has offset %#x, outside the register space (%#x)", what,
				 i, pairs[2 * i], space);
			bad(c, why, at, w[0]);
		}
		if (op == OP_LOAD_CONTEXT_REG_INDEX)
			htile_diag(c, pairs[2 * i], &pairs[2 * i + 1]);
		if (op == OP_LOAD_SH_REG_INDEX && pairs[2 * i] == SH_PGM_LO_PS)
			c->ps_lo = (struct agc_flat_draw){ .lo_by = "LOAD_SH_REG_INDEX", .lo_at = at, .lo_head = w[0],
							   .lo_where = c->where, .lo_array = va + i * 8u };
		wrote(c, op, pairs[2 * i], pairs[2 * i + 1]);
	}
}

/* a draw or dispatch at dword `at` runs the program whose PGM_LO is SH offset `lo`, if this buffer
 * wrote it: its first 256 bytes must be GPU-visible (the code of a program the buffer did not
 * point at comes from an earlier buffer: not checked) */
static void code(struct census *c, uint32_t lo, uint32_t at, uint32_t word)
{
	if (!c->sh[lo])
		return;
	uint64_t va = (uint64_t)c->sh_val[lo] << 8 | (c->sh[lo + 1] ? (uint64_t)c->sh_val[lo + 1] << 40 : 0);
	unsigned before = c->userptr;
	/* gpu()'s check, its name formatted only for an answer other than 1 (a stop or a userptr
	 * count): this runs for each program of every draw */
	int k = va ? ariel_gpu_range(va, 256) : 0;
	if (!va || k != 1) {
		char what[64];
		snprintf(what, sizeof what, "the shader program of SH %#x (%#" PRIx64 ")", 0xb000u + lo * 4u, va);
		if (va)
			gpu_answer(c, va, 256, k, what, at, word);
		else
			gpu(c, va, 256, what, at, word);
	}
	if (c->shaders < 16) {
		c->shader_va[c->shaders] = va;
		c->shader_at[c->shaders] = at;
		c->shader_reg[c->shaders] = 0xb000u + lo * 4u;
	}
	c->shaders++;
	if (c->userptr != before)
		c->shaders_userptr++;
}

/*
 * sdk/PROPOSAL-flat-slot.md: the pixel shader a draw at dword `at` runs, if this buffer pointed
 * SPI_SHADER_PGM_LO_PS (SH 0x8) at it, with its flat inputs: SPI_PS_INPUT_CNTL_0..31 (context
 * 0x191 + n, gfx10.json) whose FLAT_SHADE [10] is set as the buffer wrote them at this draw. One
 * the buffer did not write is not flat: the system preamble's CLEAR_STATE runs before each title
 * buffer (agc_submit_gpu.c) and clears it to 0.
 */
#define CX_SPI_PS_INPUT_CNTL_0  0x191u
static void flat_slot(struct census *c, uint32_t at, uint32_t word)
{
	if (!c->sh[SH_PGM_LO_PS])
		return;
	uint64_t va = (uint64_t)c->sh_val[SH_PGM_LO_PS] << 8 |
		      (c->sh[SH_PGM_LO_PS + 1] ? (uint64_t)c->sh_val[SH_PGM_LO_PS + 1] << 40 : 0);
	struct agc_flat_draw d = c->ps_lo;
	d.cntl = &c->cx_val[CX_SPI_PS_INPUT_CNTL_0];
	d.written = 0;
	for (unsigned n = 0; n < 32; n++)
		if (c->cx[CX_SPI_PS_INPUT_CNTL_0 + n])
			d.written |= 1u << n;
	char why[384];
	if (ariel_agc_flat_slot(va, &d, why, sizeof why) < 0)
		bad(c, why, at, word);
}

/*
 * A tessellated draw (research/libSceAgc-tessellation-notes.md, option A2): a draw at dword `at`
 * with HS_EN (bit 2) in the VGT_SHADER_STAGES_EN (context 0x2d5, gfx10.json 0x28b54) this buffer
 * wrote. A buffer that did not write the register draws with HS_EN clear: the system preamble's
 * CLEAR_STATE runs before each title buffer (agc_submit_gpu.c).
 * - The draw reaches the GPU, as on the console. Until 2026-12-11 the first one stopped the run
 *   unless ariel-run was given --allow-tess (no tessellated draw had run on gfx1013, and a frozen
 *   board needed the author); title D has since run thousands on the board, title F its first
 *   ones up to its first cutscene, and the board's
 *   power is switched remotely, so the stop was removed (the author, 2026-12-11;
 *   research/libSceAgc-tessellation-notes.md, "Amendment A2-1").
 * - A title that set no factor ring (sceAgcDriverSetTFRing) stops by name: the console's
 *   default ring (0xff0000000, agc_driver.c) is not mapped in Ariel and the preamble writes no
 *   VGT_TF_MEMORY_BASE without one. Otherwise the draw is counted and the first ones logged with
 *   the hull program (SPI_SHADER_PGM_LO_LS SH 0x148 a whole hull shader or a front half, _HS SH
 *   0x108 a back half: agc_shader.c) and the VGT_LS_HS_CONFIG (context 0x2d6, 0x28b58) and
 *   VGT_TF_PARAM (context 0x2db, 0x28b6c) the buffer wrote.
 */
#define CX_VGT_SHADER_STAGES_EN 0x2d5u
#define CX_VGT_LS_HS_CONFIG     0x2d6u
#define CX_VGT_TF_PARAM         0x2dbu
#define STAGES_HS_EN            (1u << 2)

static unsigned g_tess_draws;

/* the tessellated draws walked so far (ariel-run --run-for's summary, the tests) */
unsigned ariel_agc_submit_tess_draws(void)
{
	return g_tess_draws;
}

void ariel_agc_submit_report_tess(void)
{
	if (g_tess_draws)
		printf("[run] %u tessellated draw(s) (HS_EN) in the title's buffers\n", g_tess_draws);
}

/*
 * The registers research/libSceAgc-tessellation-gfx10-state.md ranks as causes of title D's hang,
 * kept with each tessellated draw (gfx10.json): GE_CNTL uconfig 0x25b (0x3096c),
 * SPI_SHADER_PGM_RSRC2_HS SH 0x10b (0xb42c, LDS_SIZE), SPI_SHADER_PGM_RSRC3_HS SH 0x107 (0xb41c),
 * VGT_GS_ONCHIP_CNTL context 0x291 (0x28a44), VGT_PRIMITIVEID_EN context 0x2a1 (0x28a84),
 * VGT_TESS_DISTRIBUTION context 0x2d4 (0x28b50).
 */
enum { TR_UC, TR_SH, TR_CX };
static const struct { const char *name; uint8_t space; uint16_t off; } k_tess_regs[6] = {
	{ "GE_CNTL", TR_UC, 0x25b }, { "RSRC2_HS", TR_SH, 0x10b }, { "RSRC3_HS", TR_SH, 0x107 },
	{ "VGT_GS_ONCHIP_CNTL", TR_CX, 0x291 }, { "VGT_PRIMITIVEID_EN", TR_CX, 0x2a1 },
	{ "VGT_TESS_DISTRIBUTION", TR_CX, 0x2d4 },
};

/*
 * The indirect draws' packets (agc_cb.c draw_indirect_multi, the console's: AnyPS5 DrawIndexed.cpp;
 * mesa radv_cmd_buffer.c radv_cs_emit_indirect_draw_packet): dword 1 the arguments' offset from
 * SET_BASE, 4 the control word (COUNT_INDIRECT_ENABLE bit 30), 5 the count (the maximum when read
 * from memory), 6-7 the count's address, 8 the stride. A draw's arguments: 5 dwords indexed
 * (index count, instance count, first index, vertex offset, first instance), 4 not (vertex count,
 * instance count, first vertex, first instance): Vulkan's VkDrawIndexedIndirectCommand and
 * VkDrawIndirectCommand, which RADV hands to these packets as they are. Read with ariel_mem_peek
 * (the count) and ariel_mem_read (the record, in one read): never a fault. Only for a report: the
 * run's first tessellated draw (tess_dump, on the submit thread: that one draw pays about ten reads
 * of /proc/self/mem through the kernel, ttm_bo_vm_access for a BO: these two, the count and the
 * arguments, and tess_dump's eight ariel_mem_peek calls for the HS table's four V#) and a buffer
 * that did not finish (print_tess, on the worker at the stop); no other draw on the submit thread
 * reads. A range reserved again
 * PROT_NONE reads its values (zeros when fresh), not "unreadable" (mem_peek.h).
 */
static void tess_read_now(const struct agc_tess *t, struct tess_read *r)
{
	uint64_t v;
	memset(r, 0, sizeof *r);
	if ((t->control >> 30 & 1u) && ariel_mem_peek(t->count_va, 4, &v))
		r->count_ok = true, r->count = (uint32_t)v;
#if AGC_TESS_DUMP_MUTATION == 2         /* control (make check): the arguments read at SET_BASE, the offset left out */
	const uint64_t at = t->base;
#else
	const uint64_t at = t->base + t->offset;
#endif
	r->args_ok = ariel_mem_read(at, r->args, 4u * t->nargs);
}

/* "count N, arguments a b c d e" as read (the count only when read from memory) */
static void tess_read_text(const struct agc_tess *t, const struct tess_read *r, char *buf, size_t n)
{
	int len = 0;
	if (t->control >> 30 & 1u)
		len = r->count_ok ? snprintf(buf, n, "count %u, ", r->count) : snprintf(buf, n, "count unreadable, ");
	if (!r->args_ok) {
		snprintf(buf + len, n - len, "arguments unreadable");
		return;
	}
	len += snprintf(buf + len, n - len, "arguments");
	for (unsigned k = 0; k < t->nargs; k++)
		len += snprintf(buf + len, n - len, " %d", (int32_t)r->args[k]);
}

/* a tessellated draw's state as its lines print it (the walk's and print_tess's); `now`: memory
 * read again at the stop (print_tess), NULL elsewhere */
static const char *tess_fields(const struct agc_tess *t, const struct tess_read *now, char *buf, size_t n)
{
	char cfg[32] = "not written", tf[32] = "not written";
	if (t->ls_hs_config_set)
		snprintf(cfg, sizeof cfg, "%#x", t->ls_hs_config);
	if (t->tf_param_set)
		snprintf(tf, sizeof tf, "%#x", t->tf_param);
	int len = snprintf(buf, n, "stages %#x, program LS %#" PRIx64 " HS %#" PRIx64 " (0: not written here), "
			   "VGT_LS_HS_CONFIG %s, VGT_TF_PARAM %s, factor ring %#" PRIx64 " %#x bytes", t->stages, t->ls,
			   t->hs, cfg, tf, t->ring, t->ring_size);
	for (unsigned k = 0; k < 6 && len < (int)n; k++)
		len += (t->set >> k & 1u) ? snprintf(buf + len, n - len, ", %s %#x", k_tess_regs[k].name, t->reg[k])
					  : snprintf(buf + len, n - len, ", %s not written", k_tess_regs[k].name);
	if (!t->multi || len >= (int)n)
		return buf;
	char cnt[64] = "", rd[160] = "not read (the run's first tessellated draw only)";
	if (t->control >> 30 & 1u)
		snprintf(cnt, sizeof cnt, " (read from memory at %#" PRIx64 ")", t->count_va);
	len += snprintf(buf + len, n - len, ", indirect multi: base %#" PRIx64 " offset %#x control %#x count %u%s stride "
			"%u, first arguments at %#" PRIx64, t->base, t->offset, t->control, t->count, cnt, t->stride,
			t->base + t->offset);
	if (t->walk_read)
		tess_read_text(t, &t->walk, rd, sizeof rd);
	if (len < (int)n)
		len += snprintf(buf + len, n - len, "; at walk time: %s", rd);
	if (now && len < (int)n) {
		tess_read_text(t, now, rd, sizeof rd);
		snprintf(buf + len, n - len, "; now: %s", rd);
	}
	return buf;
}

/*
 * The first tessellated draw of the run, once (title D's tess7, 2026-12-09: the hull shaders load
 * the factor ring's and the off-chip buffer's V# from a table at user SGPRs 10-11, +0x20 and +0x30,
 * research/libSceAgc-tessellation-notes.md; the table's contents never seen). Printed: every
 * context, SH and uconfig register this buffer wrote before the draw, as the walk knows them (the
 * last value of each; uconfig the first AGC_MAX_UC offsets), the user SGPRs 0-31 of the HS, LS and
 * GS stages, and the 0x40 bytes at the pointer in the HS stage's user SGPRs 10-11 as four buffer
 * V#. Addresses: the space's base plus 4 x the dword offset (mesa sid.h SI_CONTEXT_REG_OFFSET
 * 0x28000, SI_SH_REG_OFFSET 0xB000, CIK_UCONFIG_REG_OFFSET 0x30000). The merged LS-HS stage's user
 * data on gfx10 is SPI_SHADER_USER_DATA_HS_0.. (mesa radv_shader_info.c radv_get_user_data_0:
 * GFX10+ TESS_CTRL and VERTEX before it, R_00B430_SPI_SHADER_USER_DATA_HS_0; gfx10.json
 * SPI_SHADER_USER_DATA_HS_0 0xb430, _HS_10 0xb458, _HS_11 0xb45c; _LS_0 0xb530, _GS_0 0xb230).
 * The V# fields: mesa gfx10-rsrc.json SQ_BUF_RSRC_WORD0 the base's low 32 bits, WORD1
 * BASE_ADDRESS_HI [15:0], STRIDE [29:16], SWIZZLE_ENABLE [31], WORD2 the number of records, WORD3
 * DST_SEL_X..W [11:0], FORMAT [18:12], INDEX_STRIDE [22:21], ADD_TID_ENABLE [23], OOB_SELECT
 * [29:28], TYPE [31:30] (0 a buffer). The table is read with ariel_mem_peek (mem_peek.h): never a
 * fault. The shader's header is not printed: the walk has only the program address, and nothing
 * maps a program back to its header (agc_shader.c keeps none).
 */
#define SH_USER_DATA_HS_0       0x10cu  /* 0xb430 */
#define SH_USER_DATA_LS_0       0x14cu  /* 0xb530 */
#define SH_USER_DATA_GS_0       0x8cu   /* 0xb230 */

static void dump_space(const char *name, const uint8_t *set, const uint32_t *val, uint32_t n, uint32_t base)
{
	char line[256];
	unsigned count = 0, on = 0;
	for (uint32_t i = 0; i < n; i++)
		count += set[i] != 0;
	printf("[agcdriver] first tessellated draw: %s registers written before it: %u\n", name, count);
	int len = 0;
	for (uint32_t i = 0; i < n; i++) {
		if (!set[i])
			continue;
		if (!on)
			len = snprintf(line, sizeof line, "[agcdriver] first tessellated draw: %s", name);
		len += snprintf(line + len, sizeof line - len, " %#x=%#x", base + i * 4u, val[i]);
		if (++on == 8) {
			printf("%s\n", line);
			on = 0;
		}
	}
	if (on)
		printf("%s\n", line);
}

static void dump_user_sgprs(const struct census *c, const char *stage, uint32_t first)
{
	char line[1024];        /* 32 x " 31=0xffffffff" and the prefix: under 600 bytes */
	int len = snprintf(line, sizeof line, "[agcdriver] first tessellated draw: %s user SGPRs 0-31 (SH %#x..):", stage,
			   0xb000u + first * 4u);
	for (uint32_t k = 0; k < 32; k++)
		len += c->sh[first + k] ? snprintf(line + len, sizeof line - len, " %u=%#x", k, c->sh_val[first + k])
					: snprintf(line + len, sizeof line - len, " %u=-", k);
	printf("%s (-: not written in this buffer)\n", line);
}

/* one buffer V# as the dump prints it (fields above) */
static void dump_vsharp(uint32_t off, const uint32_t v[4])
{
#if AGC_TESS_DUMP_MUTATION == 1         /* control (make check): the number of records read from word 3 */
	const uint32_t records = v[3];
#else
	const uint32_t records = v[2];
#endif
	printf("[agcdriver] first tessellated draw: table +0x%02x V# %08x %08x %08x %08x: base %#" PRIx64 " stride %u "
	       "num_records %#x, dst_sel %#x format %u index_stride %u add_tid %u oob_select %u type %u swizzle %u\n",
	       off, v[0], v[1], v[2], v[3], (uint64_t)v[0] | (uint64_t)(v[1] & 0xffffu) << 32, (v[1] >> 16) & 0x3fffu,
	       records, v[3] & 0xfffu, (v[3] >> 12) & 0x7fu, (v[3] >> 21) & 3u, (v[3] >> 23) & 1u, (v[3] >> 28) & 3u,
	       v[3] >> 30, v[1] >> 31);
}

static void tess_dump(const struct census *c, const struct agc_tess *d, uint32_t at, uint32_t word)
{
	char in[64] = "";
	if (c->where)
		snprintf(in, sizeof in, " of the jump target %#" PRIx64, c->where);
	printf("[agcdriver] first tessellated draw (0) at dword %u%s (%#x): the registers this buffer set before it, as "
	       "the walk knows them\n", at, in, word);
	char f[1024];
	printf("[agcdriver] first tessellated draw: state: %s\n", tess_fields(d, NULL, f, sizeof f));
	dump_space("context", c->cx, c->cx_val, 0x400u, 0x28000u);
	dump_space("sh", c->sh, c->sh_val, 0x400u, 0xb000u);
	printf("[agcdriver] first tessellated draw: uconfig registers written before it: %u kept (Ariel's bound %u; %u "
	       "write(s) to others not kept)\n", c->nuc, AGC_MAX_UC, c->uc_lost);
	char line[256];
	int len = 0;
	unsigned on = 0;
	for (unsigned k = 0; k < c->nuc; k++) {
		if (!on)
			len = snprintf(line, sizeof line, "[agcdriver] first tessellated draw: uconfig");
		len += snprintf(line + len, sizeof line - len, " %#x=%#x", 0x30000u + c->uc_val[k].off * 4u, c->uc_val[k].val);
		if (++on == 8) {
			printf("%s\n", line);
			on = 0;
		}
	}
	if (on)
		printf("%s\n", line);
	dump_user_sgprs(c, "HS", SH_USER_DATA_HS_0);
	dump_user_sgprs(c, "LS", SH_USER_DATA_LS_0);
	dump_user_sgprs(c, "GS", SH_USER_DATA_GS_0);
	if (!c->sh[SH_USER_DATA_HS_0 + 10] || !c->sh[SH_USER_DATA_HS_0 + 11]) {
		printf("[agcdriver] first tessellated draw: HS user SGPRs 10-11 not both written in this buffer: no "
		       "table read\n");
		return;
	}
	uint64_t t = (uint64_t)c->sh_val[SH_USER_DATA_HS_0 + 10] | (uint64_t)c->sh_val[SH_USER_DATA_HS_0 + 11] << 32;
	printf("[agcdriver] first tessellated draw: the table at %#" PRIx64 " (HS user SGPRs 10-11), 0x40 bytes as four "
	       "buffer V#\n", t);
	for (uint32_t off = 0; off < 0x40u; off += 16u) {
		uint64_t lo, hi;
		if (!ariel_mem_peek(t + off, 8, &lo) || !ariel_mem_peek(t + off + 8u, 8, &hi)) {
			printf("[agcdriver] first tessellated draw: table +0x%02x unreadable (errno %d)\n", off, errno);
			continue;
		}
		const uint32_t v[4] = { (uint32_t)lo, (uint32_t)(lo >> 32), (uint32_t)hi, (uint32_t)(hi >> 32) };
		dump_vsharp(off, v);
	}
}

/* an indirect draw's packet fields (tess_read_now above for the layout); no memory read here */
static void tess_indirect(const struct census *c, const uint32_t *w, struct agc_tess *t)
{
	const uint32_t op = (w[0] >> 8) & 0xffu;
	if ((op != OP_DRAW_INDEX_INDIRECT_MULTI && op != OP_DRAW_INDIRECT_MULTI) || ((w[0] >> 16) & 0x3fffu) + 2u < 9u)
		return;
	t->multi = true;
	t->base = c->indirect_base[0];
	t->offset = w[1];
	t->control = w[4];
	t->count = w[5];
	t->count_va = (uint64_t)w[6] | (uint64_t)w[7] << 32;
	t->stride = w[8];
	t->nargs = op == OP_DRAW_INDEX_INDIRECT_MULTI ? 5u : 4u;
}

/*
 * The GFX10 VERT_GRP_SIZE rule's warning (sdk/PROPOSAL-ge-cntl-vert-grp.md, 1A): sceAgcCreatePrimState
 * lowers GE_CNTL.VERT_GRP_SIZE to VGT_GS_ONCHIP_CNTL.ES_VERTS_PER_SUBGRP - 5 (agc_shader.c,
 * vert_grp_rule; Mesa 26.2.4 radeonsi gfx/si_state_shaders.cpp:1300-1316, RADV
 * radv_cmd_buffer.c:3282-3293). A non-tessellated draw (no HS_EN) of a buffer that wrote both
 * registers with the rule broken (ES not 256 and above 5, VERT_GRP_SIZE above ES - 5) is printed
 * once per process, no stop: a title that writes GE_CNTL another way shows here (then 1B). Fields
 * (gfx10.json): GE_CNTL VERT_GRP_SIZE bits 9-17, VGT_GS_ONCHIP_CNTL (context 0x291, 0x28a44)
 * ES_VERTS_PER_SUBGRP bits 0-10. A buffer that wrote only one of them is not judged: the other's
 * value comes from an earlier buffer or the preamble, which the walk does not see.
 */
#define CX_VGT_GS_ONCHIP_CNTL   0x291u

static int g_vert_grp_warned;
static unsigned g_vert_grp_broken;

/* the non-tessellated draws walked with the rule broken (the tests) */
unsigned ariel_agc_submit_vert_grp_broken(void)
{
	return __atomic_load_n(&g_vert_grp_broken, __ATOMIC_RELAXED);
}

static void vert_grp_check(const struct census *c, uint32_t at)
{
	if (!c->ge_cntl_set || !c->cx[CX_VGT_GS_ONCHIP_CNTL])
		return;
	uint32_t es = c->cx_val[CX_VGT_GS_ONCHIP_CNTL] & 0x7ffu, vert = c->ge_cntl >> 9 & 0x1ffu;
	if (es == 256u || es <= 5u || vert <= es - 5u)
		return;
	__atomic_add_fetch(&g_vert_grp_broken, 1, __ATOMIC_RELAXED);
	if (!__atomic_exchange_n(&g_vert_grp_warned, 1, __ATOMIC_RELAXED))
		printf("[agc] a draw's GE_CNTL %#x (VERT_GRP_SIZE %u) breaks the GFX10 VERT_GRP_SIZE rule with "
		       "VGT_GS_ONCHIP_CNTL %#x (ES_VERTS_PER_SUBGRP %u, wants at most %u), at dword %u (written outside "
		       "sceAgcCreatePrimState?); printed once, the run goes on\n", c->ge_cntl, vert,
		       c->cx_val[CX_VGT_GS_ONCHIP_CNTL], es, es - 5u, at);
}

static void tess_draw(struct census *c, const uint32_t *w, uint32_t at, uint32_t word)
{
	if (c->queue)
		return;
	if (!c->cx[CX_VGT_SHADER_STAGES_EN] || !(c->cx_val[CX_VGT_SHADER_STAGES_EN] & STAGES_HS_EN)) {
		vert_grp_check(c, at);
		return;
	}
	uint64_t ring;
	uint32_t ring_size;
	ariel_agc_tf_ring(&ring, &ring_size);
	if (!ring)
		bad(c, "a tessellated draw (HS_EN in VGT_SHADER_STAGES_EN) and the title set no factor ring "
		    "(sceAgcDriverSetTFRing): the console's default ring is not mapped in Ariel", at,
		    c->cx_val[CX_VGT_SHADER_STAGES_EN]);
	unsigned n = __atomic_fetch_add(&g_tess_draws, 1, __ATOMIC_RELAXED);
	struct agc_tess t = {
		.n = n, .at = at, .word = word, .stages = c->cx_val[CX_VGT_SHADER_STAGES_EN],
		.ls_hs_config = c->cx_val[CX_VGT_LS_HS_CONFIG], .tf_param = c->cx_val[CX_VGT_TF_PARAM],
		.ls_hs_config_set = c->cx[CX_VGT_LS_HS_CONFIG] != 0, .tf_param_set = c->cx[CX_VGT_TF_PARAM] != 0,
		.ring_size = ring_size, .where = c->where, .ring = ring, .cut = c->ncuts,
		.top = c->where ? c->top_jump : 0,
		.ls = c->sh[0x148] ? (uint64_t)c->sh_val[0x148] << 8 | (c->sh[0x149] ? (uint64_t)c->sh_val[0x149] << 40 : 0) : 0,
		.hs = c->sh[0x108] ? (uint64_t)c->sh_val[0x108] << 8 | (c->sh[0x109] ? (uint64_t)c->sh_val[0x109] << 40 : 0) : 0,
	};
	for (unsigned k = 0; k < 6; k++) {
		const unsigned o = k_tess_regs[k].off;
		const bool set = k_tess_regs[k].space == TR_UC ? c->ge_cntl_set : k_tess_regs[k].space == TR_SH ? c->sh[o] : c->cx[o];
		t.reg[k] = k_tess_regs[k].space == TR_UC ? c->ge_cntl : k_tess_regs[k].space == TR_SH ? c->sh_val[o] : c->cx_val[o];
		t.set |= (uint32_t)set << k;
	}
	tess_indirect(c, w, &t);
	if (!n) {                       /* the run's first: its memory read at walk time, once */
		if (t.multi)
			tess_read_now(&t, &t.walk), t.walk_read = true;
		tess_dump(c, &t, at, word);
	}
	/* kept for the report of a buffer that does not finish (print_tess): the first AGC_MAX_TESS,
	 * the rest counted */
#if AGC_TESS_MUTATION == 1      /* control (make check): the buffer's second tessellated draw dropped unsaid */
	if (c->ntess == 1)
		goto logged;
#endif
	if (!c->ntess)
		c->tess_list = tess_list_take();
	if (c->tess_list && c->ntess < AGC_MAX_TESS)
		g_tess_lists[c->tess_list - 1u][c->ntess] = t;
	c->ntess++;
#if AGC_TESS_MUTATION == 1
logged:
#endif
	if (n < 8) {
		char f[1024];
		printf("[agcdriver] SubmitDcb: tessellated draw %u at dword %u (%#x): %s\n", n, at, word,
		       tess_fields(&t, NULL, f, sizeof f));
	}
}

/* a census table with room for one more: `heap` (cap entries; NULL while the first `small` lie in
 * `first`), doubled when full; NULL with no memory */
static void *table_grow(void *heap, const void *first, unsigned small, unsigned *cap, size_t size)
{
	unsigned to = heap ? *cap * 2u : small * 2u;
	void *t = realloc(heap, to * size);
	if (!t)
		return NULL;
	if (!heap)
		memcpy(t, first, small * size);
	*cap = to;
	return t;
}

/* the piece [c->start, end) ends here, followed by cut `cut` (-1: none); an empty piece is kept
 * only for its cut */
static void end_piece(struct census *c, const uint32_t *end, int cut, uint32_t at, uint32_t word)
{
	if (end <= c->start && cut < 0)
		return;
	if (c->npieces == (c->piece_heap ? c->piece_cap : AGC_SMALL_PIECES)) {
		struct piece *t = table_grow(c->piece_heap, c->piece_small, AGC_SMALL_PIECES, &c->piece_cap, sizeof *t);
		if (!t)
			bad(c, "no memory for the table of the buffer's runs", at, word);
		c->piece_heap = t;
	}
	(c->piece_heap ? c->piece_heap : c->piece_small)[c->npieces++] = (struct piece){ (uint64_t)(uintptr_t)c->start,
						  end > c->start ? (uint32_t)(end - c->start) : 0u, cut };
}

/* the census's cut table in use (cut_small until a buffer has more than AGC_SMALL_CUTS cuts) */
static struct cut *census_cuts(struct census *c)
{
	return c->cut_heap ? c->cut_heap : c->cut_small;
}

static void census_free(struct census *c)
{
	free(c->cut_heap);
	c->cut_heap = NULL;
	free(c->piece_heap);
	c->piece_heap = NULL;
}

/*
 * A cut at dword `at` of buffer p: the piece before it ends at `end`, the next begins at `resume`.
 * hold: a wait carried on the CPU (W-A), which ends a part (next_part) and takes no GPU slot; the
 * other cuts (flips, rendering waits, interrupt releases) take one slot of their submission each.
 * No bound on either: as many as the title writes.
 */
static struct cut *new_cut(struct census *c, const uint32_t *p, uint32_t at, uint32_t end, uint32_t resume,
			   uint32_t word, bool hold)
{
	if (c->ncuts == (c->cut_heap ? c->cut_cap : AGC_SMALL_CUTS)) {
		struct cut *t = table_grow(c->cut_heap, c->cut_small, AGC_SMALL_CUTS, &c->cut_cap, sizeof *t);
		if (!t)
			bad(c, "no memory for the table of the buffer's cuts", at, word);
		c->cut_heap = t;
	}
	end_piece(c, p + end, (int)c->ncuts, at, word);
	c->start = p + resume;
	struct cut *k = &census_cuts(c)[c->ncuts++];
	memset(k, 0, sizeof *k);
	k->end = end;
	k->where = c->where;
	k->hold = hold;
	return k;
}

/*
 * The buffer's opening (amendment 2, W2-a): the packets before the first one that sets or uses
 * register state. Those that do not: NOP, the thread-trace tag, a wait, COPY_DATA, WRITE_DATA,
 * RELEASE_MEM, ACQUIRE_MEM, EVENT_WRITE, DMA_DATA, COND_WRITE, ATOMIC_MEM (the amendment's list);
 * any other packet ends the opening (a jump, a COND_EXEC and SET_PREDICATION among them). A wait on
 * memory there is carried out on the CPU; one after it stays on the GPU, as before, because a cut
 * makes two kernel jobs and register state does not cross jobs (W2-b, the restore, is not built).
 * The thread-trace tag: SET_UCONFIG_REG of SQ_THREAD_TRACE_USERDATA_2/3 (uconfig 0x342, gfx10.json),
 * one or two registers, the console's frame around every wait (agc_cb.c record_wait).
 */
static bool trace_tag(uint32_t op, const uint32_t *w, uint32_t n)
{
	return op == OP_SET_UCONFIG_REG && (w[1] & 0xffffu) == 0x342u && n <= 4u;
}

static bool keeps_opening(uint32_t op, const uint32_t *w, uint32_t n)
{
	switch (op) {
	case OP_NOP:
	case OP_WAIT_REG_MEM:
	case OP_WAIT_REG_MEM64:
	case OP_COPY_DATA:
	case OP_WRITE_DATA:
	case OP_RELEASE_MEM:
	case OP_ACQUIRE_MEM:
	case OP_EVENT_WRITE:
	case OP_DMA_DATA:
	case OP_COND_WRITE:
	case OP_ATOMIC_MEM:
		return true;
	}
	return trace_tag(op, w, n);
}

/* the kinds of a wait left on the GPU (amendment 2): after the opening (W2-a), on a register (the CPU
 * cannot read one), predicated (the CPU does not follow SET_PREDICATION). One with operation bits not
 * 0 stops the run (wait_operation_stop) */
enum { GW_AFTER_STATE, GW_REGISTER, GW_PREDICATED, GW_KINDS };
static const char *const k_gw_kind[GW_KINDS] = {
	"after the buffer's first packet that sets or uses register state (W2-a)",
	"on a register (mem_space 0: the CPU cannot read it)",
	"predicated (the CPU does not follow SET_PREDICATION)",
};
static bool g_cut_waits = true;

void ariel_agc_submit_cut_waits(bool on)
{
	__atomic_store_n(&g_cut_waits, on, __ATOMIC_RELAXED);
}

/* The color target each display buffer was last rendered through (slot 0..15 of any port), as the
 * CB registers stood at a draw: the flip of that buffer decompresses it (amendment 1). Kept across
 * buffers: a title may render a frame in one buffer and flip it in the next. */
static pthread_mutex_t g_tlock = PTHREAD_MUTEX_INITIALIZER;
static struct agc_target g_slot_target[16];
static bool g_slot_have[16];

static void bad(const struct census *c, const char *why, uint32_t at, uint32_t word);

/* at a draw: every CB target whose base is a registered DCC display buffer */
static void capture_targets(const struct census *c, uint32_t at, uint32_t word)
{
	for (unsigned t = 0; t < 8; t++) {
		uint32_t b = 0x318u + 0xfu * t;
		if (!c->cx[b])
			continue;
		const uint32_t *v = c->cx_val;
		uint64_t va = (uint64_t)v[b] << 8 | (uint64_t)(v[0x390u + t] & 0xffu) << 40;
		int handle;
		uint64_t meta;
		int slot = ariel_videoout_slot_at(va, &handle, &meta);
		if (slot < 0 || slot >= 16 || !meta || !(v[b + 4u] & (1u << 28)))   /* INFO.DCC_ENABLE [28] */
			continue;
		struct agc_target x;
		memset(&x, 0, sizeof x);
		for (unsigned i = 0; i < 14; i++)
			x.cb[i] = v[b + i];
		x.base_ext = v[0x390u + t];
		x.cmask_base_ext = v[0x398u + t];
		x.fmask_base_ext = v[0x3a0u + t];
		x.dcc_base_ext = v[0x3a8u + t];
		x.attrib2 = v[0x3b0u + t];
		x.attrib3 = v[0x3b8u + t];
		x.width = (x.attrib2 >> 14 & 0x3fffu) + 1u;            /* MIP0_WIDTH [27:14] */
		x.height = (x.attrib2 & 0x3fffu) + 1u;                 /* MIP0_HEIGHT [13:0] */
		x.dcc_va = (uint64_t)x.cb[13] << 8 | (uint64_t)(x.dcc_base_ext & 0xffu) << 40;
		/* the DCC keys' extent: up to the metadata the title registered right after them (title
		 * A: 0xC000 bytes, 20261108-104231-system); any other layout is not known */
		if (meta <= x.dcc_va || meta - x.dcc_va > 0x100000u)
			bad(c, "a DCC display buffer whose CB DCC does not lie just before its registered metadata (its size "
			    "is not known)", at, word);
		x.dcc_bytes = meta - x.dcc_va;
		pthread_mutex_lock(&g_tlock);
		g_slot_target[slot] = x;
		g_slot_have[slot] = true;
		pthread_mutex_unlock(&g_tlock);
	}
}

static const char *op_name(unsigned op);

/*
 * A compute buffer (c->queue set; sdk/PROPOSAL-compute-queue/proposal.md, Concretely 4): the packets Ariel's
 * Acb* writers and the Cb* writers both buffers share emit pass on to the checks below; what only the
 * graphics engine takes stops the run by name, and so does what no compute buffer has carried yet
 * (whether the compute engine takes it is not read: a stop, not a guess). Null: it passes.
 */
static const char *not_on_compute(uint32_t op, const uint32_t *w, uint32_t n)
{
	switch (op) {
	case OP_NOP:
		if (n == AGC_FLIP_DWORDS && w[1] == AGC_FLIP_MAGIC)
			return "a flip (sceAgcAcbSetFlip: the compute queue's worker does not carry out flips yet)";
		if (n == AGC_WAIT_DWORDS && w[1] == AGC_WAIT_MAGIC)
			return "a rendering wait (sceAgcAcbWaitUntilSafeForRendering: the compute queue's worker "
			       "has no gate yet)";
		return NULL;
	case OP_WAIT_REG_MEM:
	case OP_WAIT_REG_MEM64:
		/* mesa sid.h:95 WAIT_REG_MEM_PFP (1 << 8): the compute engine has no PFP (AcbWaitRegMem
		 * writes 0 there) */
		if (n >= 2u && (w[1] & (1u << 8)))
			return "a WAIT_REG_MEM on the PFP (the compute engine has none)";
		return NULL;
	case OP_WRITE_DATA:
	case OP_EVENT_WRITE:
	case OP_RELEASE_MEM:
	case OP_ACQUIRE_MEM:
	case OP_DMA_DATA:
	case OP_COPY_DATA:
	case OP_COND_WRITE:
	case OP_SET_SH_REG:
	case OP_LOAD_SH_REG_INDEX:
	case OP_DISPATCH_DIRECT:
	case OP_DISPATCH_INDIRECT:
	case OP_SET_BASE:
	case OP_REWIND:
	case OP_COND_EXEC:              /* sceAgcAcbCondExec: the Dcb form's words (mesa's mec COND_EXEC) */
	case OP_ATOMIC_MEM:             /* sceAgcAcbAtomicMem (mesa's mec ATOMIC_MEM); checked in the walk */
		return NULL;
	case OP_MEM_SEMAPHORE:
		/* sceAgcAcbMemSemaphore: a wait (SEM_SEL 7, nvd.h) holds the queue until another queue
		 * signals the same memory, and which queue does that in title A or C has not been read;
		 * whether gfx1013's compute engine takes the packet at all is not known (mesa writes
		 * only its opcode, sid.h PKT3_MEM_SEMAPHORE) */
		return "a MEM_SEMAPHORE (who signals it, and whether this compute engine takes the "
		       "packet, is not known)";
	case OP_INDIRECT_BUFFER:
		/* sceAgcAcbJump (always a chain, the console's 0x0f900000) is followed on the CPU as the
		 * graphics walk follows sceAgcDcbJump (sdk/PROPOSAL-dcb-jump.md 1B); the 14-dword
		 * COND_INDIRECT_BUFFER stops in the walk as on the graphics queue */
		return NULL;
	case OP_SET_UCONFIG_REG:
		/* the thread-trace tag around every wait, SQ_THREAD_TRACE_USERDATA_2/3 (uconfig 0x342,
		 * gfx10.json): the console's own sceAgcAcbWaitRegMem words write it on this queue
		 * (agc_cb.c record_wait); any other uconfig register is not seen here yet */
		if (trace_tag(op, w, n))
			return NULL;
		break;
	case OP_DRAW_INDEX_2:
	case OP_DRAW_INDEX_AUTO:
	case OP_DRAW_INDIRECT:
	case OP_DRAW_INDEX_INDIRECT:
	case OP_DRAW_INDIRECT_MULTI:
	case OP_DRAW_INDEX_INDIRECT_MULTI:
	case OP_DRAW_INDEX_OFFSET_2:
	case OP_DRAW_INDEX_MULTI_INST:
	case OP_NUM_INSTANCES:
	case OP_INDEX_BASE:
	case OP_INDEX_BUFFER_SIZE:
		return "a draw or its index state (graphics only)";
	case OP_SET_CONTEXT_REG:
	case OP_LOAD_CONTEXT_REG_INDEX:
	case OP_CONTEXT_CONTROL:
	case OP_CLEAR_STATE:
		return "a context register write (graphics only)";
	case OP_PFP_SYNC_ME:
		return "a PFP_SYNC_ME (the compute engine has no PFP)";
	}
	return "a packet no compute buffer has carried yet (whether the compute engine takes it is not read)";
}

static bool trace_on(void);
static bool nop_is_draw(uint32_t op);
static bool nop_header(uint32_t *w);

/*
 * ARIEL_AGC_NOP_WORK=1 (a diagnosis, not the console's way; read once, any other value stops): every
 * draw (nop_is_draw) and every dispatch (mesa sid.h PKT3_DISPATCH_DIRECT 0x15, PKT3_DISPATCH_INDIRECT
 * 0x16) the walk meets becomes a NOP of the same length, so a title runs with none of its GPU
 * programs. Done in the walk, because what the walk does not reach is not submitted: the kernel gets
 * the walk's pieces only (add_run, cq_part), on the graphics and the compute queues, jump targets
 * included, and any packet, jump or predicated jump the walk cannot follow already stops the run
 * before the buffer is queued. Stops of its own, for what could still start a program:
 *   - in the walk, a draw or dispatch that cannot become a NOP (nop_header), and a NOP of count 0x3fff
 *     that is not the pad 0xffff1000 itself: the CP may read it as one dword, and its body as packets;
 *   - in the walk, what makes the GPU wait for work that no longer runs (the waits, below);
 *   - in the queue's worker, just before the kernel gets a part: a packet that is no longer the one the
 *     walk accepted (nop_work_same), and what nop_work_scan finds.
 * Waits: a program that no longer runs writes no label, and a job at a wait on the GPU ends in the 2 s
 * stop and the kernel's ring reset. So every wait on memory is carried on the CPU ("The waits carried on
 * the CPU"), after the buffer's opening too: what keeps those on the GPU is the register state, which
 * does not cross jobs and which only the draws and dispatches use. One that cannot be (predicated, or
 * under a predication that the next job may not have) stops the run. A wait on a register cannot be read
 * on the CPU: one with compare function 0 (always) stays on the GPU, any other stops the run. Ariel
 * writes none, and the only one Mesa writes (ac_sqtt.c, the thread trace's status) waits for a running
 * trace: no source shows one that always completes. MEM_SPACE 2 and 3 have no meaning in a source (mesa
 * cp_pm4_table_data_gfx11.json: 0 a register, 1 memory) and stop. A SET_PREDICATION on a ZPASS or
 * PRIMCOUNT result with HINT 0 (wait_until_final_zpass_written, same table) waits for what the draws
 * would have written, and stops.
 * Written into the title's memory and not restored, as ARIEL_AGC_NOP_DRAWS.
 */
#ifndef AGC_NOP_WORK_MUTATION
#define AGC_NOP_WORK_MUTATION 0 /* make check: 1 (m47) the dispatches left, 2 (m48) the jump targets left, 3 (m49)
				 * a part not compared with what the walk accepted */
#endif
static pthread_once_t g_nop_work_once = PTHREAD_ONCE_INIT;
static bool g_nop_work;

static void nop_work_read(void)
{
	const char *e = getenv("ARIEL_AGC_NOP_WORK");
	if (!e || !*e)
		return;
	if (strcmp(e, "1"))
		ariel_stop("ARIEL_AGC_NOP_WORK: \"1\" is the only value\n");
	g_nop_work = true;
	printf("[agc] ARIEL_AGC_NOP_WORK is set (a diagnosis, not the console's way): every draw and dispatch of every "
	       "graphics and compute buffer, jump targets included, becomes a NOP\n");
}

static bool is_dispatch(uint32_t op)
{
	return op == OP_DISPATCH_DIRECT || op == OP_DISPATCH_INDIRECT;
}

/* the packet of n dwords at p[at]: true when it was a draw or a dispatch and is a NOP now */
static bool nop_work(struct census *c, const uint32_t *p, uint32_t at, uint32_t n, uint32_t op)
{
	const bool dispatch = is_dispatch(op);
	if (op == OP_NOP && n == 0x4001u)
		bad(c, "ARIEL_AGC_NOP_WORK: a NOP of count 0x3fff that is not the pad 0xffff1000 (the CP may read it as one "
		       "dword)", at, p[at]);
	if (!dispatch && !nop_is_draw(op))
		return false;
	if ((AGC_NOP_WORK_MUTATION == 1 && dispatch) || (AGC_NOP_WORK_MUTATION == 2 && c->where))
		return false;
	if (!nop_header((uint32_t *)(uintptr_t)&p[at]))
		bad(c, "ARIEL_AGC_NOP_WORK: a draw or dispatch that cannot become a NOP (it would read as a pad or as "
		       "Ariel's flip or wait mark)", at, p[at]);
	c->nops[dispatch]++;
	return true;
}

/* the furthest dword a COND_EXEC may skip to: far, so far, and the range of the COND_EXEC read now. One inside
 * another's range does not end the outer range: when the CP skips the outer one it never reads the inner */
static uint64_t range_end(uint64_t far, uint64_t end)
{
#if defined(AGC_CUTS_MUTATION) && AGC_CUTS_MUTATION == 9        /* control (make check, test_agc_submit_m58) */
	return end;
#endif
	return end > far ? end : far;
}

/* walks [p, p + dw) and the buffers it jumps to; stops on what the GPU must not get; fills the
 * census, its cuts and its pieces (the piece open at the end is left to the caller) */
static void walk_buf(const uint32_t *p, uint32_t dw, struct census *c, unsigned depth)
{
	static const unsigned size_of[4] = { 2, 4, 1, 0 };
	uint32_t i = 0, guard_end = 0;          /* the furthest end of a COND_EXEC's range in this buffer */
	c->start = p;
	while (i < dw) {
		const uint32_t *w = p + i;
		uint32_t h = w[0];
		if (h == NOP_PAD) {
			c->packets++;
			c->by_op[OP_NOP]++;
			i++;
			continue;
		}
		if (h >> 30 != 3u)
			bad(c, "not a type-3 PM4 packet", i, h);
		uint32_t n = ((h >> 16) & 0x3fffu) + 2u, op = (h >> 8) & 0xffu;
		if (n > dw - i)
			bad(c, "a packet past the end of the buffer", i, h);
		c->packets++;
		c->by_op[op]++;
		const char *gfx_only = c->queue ? not_on_compute(op, w, n) : NULL;
		if (gfx_only) {
			char why[200];
			snprintf(why, sizeof why, "%s in a compute buffer: %s (%#x)", gfx_only, op_name(op), op);
			bad(c, why, i, h);
		}
		if (!keeps_opening(op, w, n))
			c->state = true;        /* the opening is over (W2-a) */
		if (__builtin_expect(c->nop_work, false) && nop_work(c, p, i, n, op)) {
			i += n;
			continue;
		}
		switch (op) {
		case OP_NOP:
			/* Ariel's own flip and rendering-wait packets act here, on the CPU, which does not
			 * follow SET_PREDICATION: one with PREDICATE set (sceAgcSetPacketPredication, mesa
			 * sid.h PKT3_PREDICATE) stops instead of flipping or waiting unconditionally */
			if ((h & 1u) && ((n == AGC_FLIP_DWORDS && w[1] == AGC_FLIP_MAGIC) ||
					 (n == AGC_WAIT_DWORDS && w[1] == AGC_WAIT_MAGIC)))
				bad(c, "a predicated flip or rendering wait (the submission does not follow SET_PREDICATION)",
				    i, h);
			if (n == AGC_FLIP_DWORDS && w[1] == AGC_FLIP_MAGIC) {
				if (w[2] > 0x7fffffffu || !ariel_videoout_is_open((int)w[2]))
					bad(c, "a flip to a port that is not open", i, w[2]);
				c->flips++;
				struct cut *k = new_cut(c, p, i, i, i + n, h, false);
				k->flip = true;
				k->handle = w[2];
				k->index = (int32_t)w[3];
				k->mode = w[4];
				k->arg = (int64_t)((uint64_t)w[5] | (uint64_t)w[6] << 32);
				if (k->index >= 0 && k->index < 16) {
					pthread_mutex_lock(&g_tlock);
					if (g_slot_have[k->index]) {
						k->decompress = true;
						k->target = g_slot_target[k->index];
					}
					pthread_mutex_unlock(&g_tlock);
				}
				c->decompressed |= k->decompress;
			} else if (n == AGC_WAIT_DWORDS && w[1] == AGC_WAIT_MAGIC) {
				if (w[2] > 0x7fffffffu || !ariel_videoout_is_open((int)w[2]))
					bad(c, "a rendering wait on a port that is not open", i, w[2]);
				if (w[3] > 15u)
					bad(c, "a rendering wait on a display buffer past 15", i, w[3]);
				c->waits++;
				struct cut *k = new_cut(c, p, i, i, i + n, h, false);
				k->wait = true;
				k->handle = w[2];
				k->index = (int32_t)w[3];
			}
			break;
		case OP_WRITE_DATA: {
			uint32_t sel = (w[1] >> 8) & 0xfu;
			if (n < 5u)
				bad(c, "a WRITE_DATA with no data", i, h);
			if (sel == 0u && w[2] == 0xc343u && w[3] == 0u)
				bad(c, "a WRITE_DATA to SQ_THREAD_TRACE_USERDATA_3 (sceAgcAcbSetWorkload*'s tag: a "
				    "register write the submission has not seen on the GPU)", i, w[1]);
			if (sel != 2u && sel != 5u)
				bad(c, "a WRITE_DATA to a destination other than memory (Ariel writes only those)", i, w[1]);
			gpu(c, (uint64_t)w[2] | (uint64_t)w[3] << 32, (uint64_t)(n - 4u) * 4u, "WRITE_DATA", i, h);
			/* the data from dword 4: one dword a 32-bit value, two or more the first 8 bytes
			 * (a longer write's later locations are not listed) */
			note_write(c, i, AGC_W_WRITE_DATA, (uint64_t)w[2] | (uint64_t)w[3] << 32, n == 5u ? 4u : 8u, true,
				   n == 5u ? w[4] : (uint64_t)w[4] | (uint64_t)w[5] << 32, 0, w[1], 0);
			break;
		}
		case OP_RELEASE_MEM: {
			uint32_t dsel = (w[2] >> 29) & 7u, isel = (w[2] >> 24) & 7u;
			if (n != 8u)
				bad(c, "a RELEASE_MEM that is not 8 dwords", i, h);
			if (dsel == 1u || dsel == 2u || dsel == 3u) {
				/* 1 a 32-bit value, 2 a 64-bit one, 3 the GPU's timestamp (mesa sid.h
				 * EOP_DATA_SEL_VALUE_32BIT, _VALUE_64BIT, _TIMESTAMP) */
				gpu(c, (uint64_t)w[3] | (uint64_t)w[4] << 32, dsel == 1u ? 4u : 8u, "RELEASE_MEM", i, h);
				/* the data in dwords 5-6 (mesa ac_cmdbuf_cp.c ac_emit_cp_release_mem: address lo,
				 * hi, then data lo, hi); the timestamp only counted */
				if (dsel == 3u)
					c->stamps++;
				else
					note_write(c, i, AGC_W_RELEASE_MEM, (uint64_t)w[3] | (uint64_t)w[4] << 32,
						   dsel == 1u ? 4u : 8u, true,
						   dsel == 1u ? w[5] : (uint64_t)w[5] | (uint64_t)w[6] << 32, 0, w[1], w[2]);
			} else if (dsel)
				bad(c, "a RELEASE_MEM data selector other than 0-3 (GDS)", i, w[2]);
			uint32_t sop = (w[7] & 0x0fffffffu) - 0x08100000u;
			if (isel == 4u && w == c->s_release && sop - 1u < 3u && (sop != 2u) == c->s_push) {
				/* S's interrupt ("The context-state operations"): no cut */
				if (c->ctx_pushed == c->s_push) {
					char why[200];
					snprintf(why, sizeof why, "the console's driver gets interrupt %#x here: %s; Ariel "
						 "does not deliver it", w[7], c->s_push ? "a push inside a push" :
						 "a pop with no push");
					bad(c, why, i, w[7]);
				}
				break;
			}
			/* INT_SEL 3 is SEND_DATA_AND_WRITE_CONFIRM: the data above written after the write
			 * confirm, no interrupt (mesa sid.h EOP_INT_SEL_SEND_DATA_AFTER_WR_CONFIRM, RADV's
			 * radv_write_timestamp; sdk/include/ariel/cmdbuf.h RELEASE_MEM_INT_SEL_DATA_CONFIRM),
			 * so no cut and no event, like 0. 1, 2 and 4-7 stay interrupts (no source changes them) */
#if AGC_ISEL3_MUTATION                 /* control (make check): INT_SEL 3 taken as an interrupt */
			if (isel) {
#else
			if (isel && isel != 3u) {
#endif
				c->interrupts++;
				struct cut *k = new_cut(c, p, i, i + n, i + n, h, false);
				k->context = w[7];
			}
			break;
		}
		case OP_WAIT_REG_MEM:
		case OP_WAIT_REG_MEM64: {
			if (n != (op == OP_WAIT_REG_MEM ? 7u : 9u))
				bad(c, "a WAIT_REG_MEM of another size", i, h);
			/* dword 1 (mesa packets/cp_pm4_table_data_gfx11.json, WAIT_REG_MEM and WAIT_REG_MEM64 of
			 * the pfp, me and mec): function [2:0], mem_space [5:4] (0 a register, 1 memory),
			 * operation [7:6], engine_sel [9:8], cache_policy [26:25]; dword 2 mem_poll_addr_lo
			 * [31:2] (the 64-bit form: [31:3]), dword 3 mem_poll_addr_hi; then the reference and
			 * the mask (the 64-bit form: dwords 4-5, 6-7; AnyPS5 Pm4.cpp:600-601) */
			const bool wide = op == OP_WAIT_REG_MEM64;
			const uint32_t func = w[1] & 7u, space = (w[1] >> 4) & 3u, operation = (w[1] >> 6) & 3u;
			int kind = space != 1u ? GW_REGISTER : (h & 1u) ? GW_PREDICATED : c->state ? GW_AFTER_STATE : -1;
			/* function 7 (reserved7 in the table above; AnyPS5 Pm4.cpp: never) never ends, wherever
			 * it is: on the CPU a hold for ever, on the GPU the 2 s stop and the kernel's ring reset
			 * (amendment 2, "Which waits": it stops by name) */
			if (func == 7u)
				bad(c, "a WAIT_REG_MEM with compare function 7 (reserved: it never ends)", i, w[1]);
			if (operation && !AGC_WAITOP_MUTATION)
				wait_operation_stop(c, i, w, operation, space);
			if (w[1] & 0x10u)
				gpu(c, (uint64_t)w[2] | (uint64_t)w[3] << 32, wide ? 8u : 4u, "WAIT_REG_MEM", i, h);
			const struct agc_memwait mw = {
				i, ((uint64_t)w[2] | (uint64_t)w[3] << 32) & ~(uint64_t)(wide ? 7u : 3u),
				wide ? (uint64_t)w[4] | (uint64_t)w[5] << 32 : w[4],
				wide ? (uint64_t)w[6] | (uint64_t)w[7] << 32 : w[5], (uint8_t)func, wide };
			if (__builtin_expect(c->nop_work, false) && space == 1u) {
				if (kind == GW_PREDICATED || c->predicating)
					bad(c, "ARIEL_AGC_NOP_WORK: a predicated wait on memory, or one under a SET_PREDICATION: it "
					       "cannot be carried on the CPU, and on the GPU it may never end", i, w[1]);
				kind = -1;
			} else if (__builtin_expect(c->nop_work, false) && (space || func))
				bad(c, space ? "ARIEL_AGC_NOP_WORK: a WAIT_REG_MEM with mem_space 2 or 3 (no source says what it "
					       "waits for)" :
					       "ARIEL_AGC_NOP_WORK: a wait on a register (it may never end with no work on the "
					       "GPU, and the CPU cannot read it)", i, w[1]);
			if (kind < 0 && c->cut_waits) {
				/* W-A: a cut of its own kind, the packet left out of the pieces (as a followed
				 * jump is) */
				c->cpu_waits++;
				struct cut *k = new_cut(c, p, i, i, i + n, h, true);
				k->mw = mw;
				break;
			}
			if (kind >= 0)
				c->gpu_waits[kind]++;
			if (w[1] & 0x10u) {
				if (c->memwaits < AGC_MAX_WAITS)
					c->wait[c->memwaits] = mw;
				c->memwaits++;
			}
			break;
		}
		case OP_LOAD_CONTEXT_REG_INDEX:
		case OP_LOAD_SH_REG_INDEX:
		case OP_LOAD_UCONFIG_REG_INDEX:
			if (n != 5u)
				bad(c, "a LOAD_*_REG_INDEX that is not 5 dwords", i, h);
			load_regs(c, w, i, op == OP_LOAD_UCONFIG_REG_INDEX ? 0x4000u : 0x400u,
				  op == OP_LOAD_CONTEXT_REG_INDEX ? "LOAD_CONTEXT_REG_INDEX" :
				  op == OP_LOAD_SH_REG_INDEX ? "LOAD_SH_REG_INDEX" : "LOAD_UCONFIG_REG_INDEX");
			break;
		case OP_SET_SH_REG:
			for (uint32_t k = 0; k + 2u < n; k++)
				wrote(c, op, (w[1] & 0xffffu) + k, w[2 + k]);
			if (n >= 3u && (w[1] & 0xffffu) <= SH_PGM_LO_PS && SH_PGM_LO_PS < (w[1] & 0xffffu) + (n - 2u))
				c->ps_lo = (struct agc_flat_draw){ .lo_by = "SET_SH_REG", .lo_at = i, .lo_head = h,
								   .lo_where = c->where };
			break;
		case OP_SET_UCONFIG_REG_INDEX:
		case OP_SET_UCONFIG_REG:
			for (uint32_t k = 0; k + 2u < n; k++)
				wrote(c, op, (w[1] & 0xffffu) + k, w[2 + k]);
			if (n >= 3u && (w[1] & 0xffffu) == VGT_INDEX_TYPE_UC) {
				c->index_size = size_of[w[2] & 3u];
				if (!c->index_size)
					bad(c, "VGT_INDEX_TYPE 3", i, w[2]);
			}
			break;
		case OP_DRAW_INDEX_2: {
			if (n != 6u)
				bad(c, "a DRAW_INDEX_2 that is not 6 dwords", i, h);
			if (c->decompressed)
				bad(c, "a draw after a flip with the DCC decompress pass in the same buffer (the pass changes "
				    "the state it would run with)", i, h);
			capture_targets(c, i, h);
			for (unsigned k = 0; k + 1 < sizeof k_pgm_lo / sizeof k_pgm_lo[0]; k++)
				code(c, k_pgm_lo[k], i, h);
			tess_draw(c, w, i, h);
			flat_slot(c, i, h);
			uint64_t bytes = (uint64_t)w[1] * c->index_size;
			if (bytes) {
				gpu(c, (uint64_t)w[2] | (uint64_t)w[3] << 32, bytes, "DRAW_INDEX_2 index buffer", i, h);
				c->index_bytes += bytes;
			}
			break;
		}
		case OP_DRAW_INDEX_AUTO:
			if (n != 3u)
				bad(c, "a DRAW_INDEX_AUTO that is not 3 dwords", i, h);
			if (c->decompressed)
				bad(c, "a draw after a flip with the DCC decompress pass in the same buffer (the pass changes "
				    "the state it would run with)", i, h);
			capture_targets(c, i, h);
			for (unsigned k = 0; k + 1 < sizeof k_pgm_lo / sizeof k_pgm_lo[0]; k++)
				code(c, k_pgm_lo[k], i, h);
			tess_draw(c, w, i, h);
			flat_slot(c, i, h);
			break;
		case OP_DISPATCH_DIRECT:
			if (c->decompressed)
				bad(c, "a dispatch after a flip with the DCC decompress pass in the same buffer (the pass "
				    "changes the state it would run with)", i, h);
			code(c, 0x20c, i, h);
			break;
		case OP_CLEAR_STATE:
			if (n < 2u || (w[1] & 0xfu) > 3u)
				bad(c, "a CLEAR_STATE whose cmd is not 0-3 (clear, push, pop, push and clear)", i, n < 2u ? h : w[1]);
			break;
		case OP_CONTEXT_CONTROL:
			/* dword 2: the shadow enables, bit 31 update_shadow_enables (mesa
			 * cp_pm4_table_data_gfx11.json, pfp CONTEXT_CONTROL) */
			if (n >= 3u && (w[2] >> 31) && (w[2] & 0x7fffffffu))
				bad(c, "a CONTEXT_CONTROL that turns shadow enables on (0 0x80018001 from a user IB froze the "
				    "BC-250, docs/BOARD-FACTS/hardware-ngg-cp-shaders.md; amdgpu sets up no shadow memory "
				    "on GFX10)", i, w[2]);
			break;
		case OP_EVENT_WRITE:
			/* 0x39, PIXEL_PIPE_STAT_DUMP: 16 render backends write 8 bytes each, 16 apart
			 * (ariel_agc_pixel_pipe_stat) */
			if (n >= 2u && (w[1] & 0x3fu) == 0x39u) {
				if (n != 4u)
					bad(c, "a PIXEL_PIPE_STAT_DUMP that is not 4 dwords", i, h);
				gpu(c, (uint64_t)w[2] | (uint64_t)w[3] << 32, 15u * 16u + 8u, "PIXEL_PIPE_STAT_DUMP", i, h);
			}
			break;
		case OP_NUM_INSTANCES:
		case OP_ACQUIRE_MEM:
		case OP_PFP_SYNC_ME:
			break;
		/* libSceAgc batch 1a (research/libSceAgc-spec/batch-1a-batch-3-lots-12a-12b.md): the packets that read or write memory have
		 * their address checked; the draws and dispatches are checked as the direct ones */
		case OP_SET_BASE:
			if (n != 4u)
				bad(c, "a SET_BASE that is not 4 dwords", i, h);
#if AGC_SETBASE_MUTATION == 1          /* control (make check, m43): one base for both types */
			c->indirect_base[0] = c->indirect_base[1] = (uint64_t)(w[2] & ~7u) | (uint64_t)w[3] << 32;
#else
			c->indirect_base[w[0] >> 1 & 1u] = (uint64_t)(w[2] & ~7u) | (uint64_t)w[3] << 32;
#endif
			gpu(c, c->indirect_base[w[0] >> 1 & 1u], 4, "SET_BASE indirect arguments", i, h);
			break;
		case OP_INDEX_BASE:
			if (n != 3u)
				bad(c, "an INDEX_BASE that is not 3 dwords", i, h);
			c->index_base = (uint64_t)(w[1] & ~1u) | (uint64_t)w[2] << 32;
			break;
		case OP_INDEX_BUFFER_SIZE:
			if (n != 2u)
				bad(c, "an INDEX_BUFFER_SIZE that is not 2 dwords", i, h);
			if (c->index_base && w[1] && c->index_size) {
				gpu(c, c->index_base, (uint64_t)w[1] * c->index_size, "INDEX_BASE index buffer", i, h);
				c->index_bytes += (uint64_t)w[1] * c->index_size;
			}
			break;
		case OP_COND_EXEC:
			if (n != 5u)
				bad(c, "a COND_EXEC that is not 5 dwords", i, h);
			{
				uint64_t at = (uint64_t)(w[1] & ~3u) | (uint64_t)w[2] << 32;
				const struct agc_ctx_mem *m = ctx_mem();
				c->s_release = NULL;
				if (m && !c->queue && (at == m->label_va || at == m->label_va + 4u) && (w[4] & 0x3fffu) == 8u) {
					/* S's COND_EXEC ("The context-state operations") */
					c->s_release = w + n;
					c->s_push = at == m->label_va;
				} else
					gpu(c, at, 4, "COND_EXEC", i, h);
			}
			/* the dwords it may skip: EXEC_COUNT, dword 4 [13:0] (mesa ac_emit_cp_cond_exec; AnyPS5
			 * Pm4.cpp:293 ConditionalWordsMask) */
			guard_end = (uint32_t)range_end(guard_end, i + n + (w[4] & 0x3fffu));
			break;
		case OP_SET_PREDICATION:
			if (n != 4u)
				bad(c, "a SET_PREDICATION that is not 4 dwords", i, h);
			gpu(c, (uint64_t)(w[2] & ~0xfu) | (uint64_t)w[3] << 32, 8, "SET_PREDICATION", i, h);
			c->predicating = (w[1] >> 16 & 7u) != 0;        /* 0 ends it: radv_emit_set_predication_state */
			/* PRED_OP [18:16]: 1 ZPASS, 2 PRIMCOUNT, 3 and 4 a value in memory; HINT [12] (mesa sid.h) */
			if (__builtin_expect(c->nop_work, false) && ((w[1] >> 16 & 7u) > 4u ||
			    ((w[1] >> 16 & 7u) - 1u < 2u && !(w[1] >> 12 & 1u))))
				bad(c, "ARIEL_AGC_NOP_WORK: a SET_PREDICATION that waits for the result of draws (ZPASS or "
				       "PRIMCOUNT, HINT 0), or of an unknown operation", i, w[1]);
			break;
		case OP_DMA_DATA: {
			/* mesa sid.h (gfx9+): DST_SEL 20-21 and SRC_SEL 29-30, 0 and 3 an address (2: data, 1:
			 * GDS); BYTE_COUNT 0-25, SAS 26 / DAS 27 set = a register, not memory */
			if (n != 7u)
				bad(c, "a DMA_DATA that is not 7 dwords", i, h);
			uint32_t dsel = (w[1] >> 20) & 3u, ssel = (w[1] >> 29) & 3u, bytes = w[6] & 0x3ffffffu;
			if (bytes && (ssel == 0u || ssel == 3u) && !(w[6] >> 26 & 1u))
				gpu(c, (uint64_t)w[2] | (uint64_t)w[3] << 32, bytes, "DMA_DATA source", i, h);
			if (bytes && (dsel == 0u || dsel == 3u) && !(w[6] >> 27 & 1u))
				gpu(c, (uint64_t)w[4] | (uint64_t)w[5] << 32, bytes, "DMA_DATA destination", i, h);
			break;
		}
		case OP_DISPATCH_INDIRECT:
			if (c->queue) {
				/* the compute engine's form (sceAgcAcbDispatchIndirect; mesa's mec
				 * DISPATCH_INDIRECT): the arguments' address in the packet, three dwords
				 * of group counts there (x, y, z, as Vulkan's VkDispatchIndirectCommand) */
				if (n != 4u)
					bad(c, "a compute DISPATCH_INDIRECT that is not 4 dwords", i, h);
				gpu(c, (uint64_t)w[1] | (uint64_t)w[2] << 32, 12, "DISPATCH_INDIRECT arguments", i, h);
				code(c, 0x20c, i, h);
				break;
			}
			if (!c->indirect_base[1])
				bad(c, "a DISPATCH_INDIRECT with no compute-type SET_BASE in this buffer", i, h);
			if (c->decompressed)
				bad(c, "a dispatch after a flip with the DCC decompress pass in the same buffer (the pass "
				    "changes the state it would run with)", i, h);
			code(c, 0x20c, i, h);
			break;
		case OP_DRAW_INDIRECT:
		case OP_DRAW_INDEX_INDIRECT:
		case OP_DRAW_INDIRECT_MULTI:
		case OP_DRAW_INDEX_INDIRECT_MULTI:
		case OP_DRAW_INDEX_OFFSET_2:
		case OP_DRAW_INDEX_MULTI_INST:
			if (op != OP_DRAW_INDEX_OFFSET_2 && op != OP_DRAW_INDEX_MULTI_INST && !c->indirect_base[0])
				bad(c, "an indirect draw with no graphics-type SET_BASE in this buffer", i, h);
			if (c->decompressed)
				bad(c, "a draw after a flip with the DCC decompress pass in the same buffer (the pass changes "
				    "the state it would run with)", i, h);
			capture_targets(c, i, h);
			for (unsigned k = 0; k + 1 < sizeof k_pgm_lo / sizeof k_pgm_lo[0]; k++)
				code(c, k_pgm_lo[k], i, h);
			tess_draw(c, w, i, h);
			flat_slot(c, i, h);
			break;
		case OP_INDIRECT_BUFFER:
			if (n == 14u)
				bad(c, "a COND_INDIRECT_BUFFER (sceAgcCbBranch): the census does not follow the "
				    "buffers it may run yet", i, h);
		{
			/*
			 * sceAgcDcbJump (sdk/PROPOSAL-dcb-jump.md 1B, 2A, 3A): followed here, as AnyPS5 does
			 * (Submission.cpp:141-226). The packet does not go to the GPU: its piece ends before
			 * it, the target's pieces follow. CHAIN [20]: the target replaces the rest of this
			 * buffer (the CP never reads past the packet); without it a call: the CP runs the
			 * target, then the dword after the packet (mesa radv_amdgpu_cs.c:662-693, IB2).
			 * Fields: mesa amdgfxregs.h R_3F3 IB_SIZE [19:0], CHAIN [20].
			 */
			if (n != 4u)
				bad(c, "an INDIRECT_BUFFER that is not 4 dwords", i, h);
			if (h & 1u)
				bad(c, "a predicated jump (the submission does not follow SET_PREDICATION)", i, h);
			if (i < guard_end)
				bad(c, "a jump inside a COND_EXEC's range (the CP may skip it; the submission follows it "
				    "on the CPU)", i, h);
			if (trace_on())
				bad(c, "a jump under ARIEL_SUBMIT_TRACE=1 (the trace names dwords of the buffer handed "
				    "over only)", i, h);
			uint64_t t = (uint64_t)(w[1] & ~3u) | (uint64_t)w[2] << 32;
			uint32_t size = w[3] & 0xfffffu;
			bool chain = (w[3] >> 20) & 1u;
			if (!size)
				bad(c, "a jump of 0 dwords (what the CP does with IB_SIZE 0 is not known)", i, w[3]);
			gpu(c, t, (uint64_t)size * 4u, "the jump's target", i, h);
			if (size > JUMP_BUDGET - c->followed)
				bad(c, "more than 2^20 dwords followed through jumps in one buffer (a jump loop?)", i, h);
			if (!chain && depth == JUMP_DEPTH)
				bad(c, "more than 8 nested calls (unchained jumps)", i, h);
			c->followed += size;
			c->jumps++;
#if AGC_JUMPS_MUTATION == 1             /* control (make check): calls (CHAIN clear) neither listed nor traced */
			if (chain)
#endif
			{
				/* the stop's report (print_jumps, print_tess): graphics buffers only */
				if (!c->where)
					c->top_jump = i;
				if (!c->queue && c->njumps < AGC_MAX_JUMPS)
					c->jump[c->njumps] = (struct agc_jump){ .in = c->where, .target = t, .at = i,
										.size = size, .cut = c->ncuts, .chain = chain };
				if (!c->queue)
					c->njumps++;
			}
			end_piece(c, w, -1, i, h);
			const uint32_t *target = (const uint32_t *)(uintptr_t)t;
			if (chain) {            /* the target in place of the rest: walked as this buffer */
				p = target;
				dw = size;
				i = guard_end = 0;
				c->start = p;
				c->where = t;
				continue;
			}
			uint64_t where = c->where;
			c->where = t;
			walk_buf(target, size, c, depth + 1);
			c->where = where;
			c->start = w + n;
			break;
		}
		/* libSceAgc lot 12b (research/libSceAgc-spec/batch-1a-batch-3-lots-12a-12b.md); field positions: mesa
		 * packets/cp_pm4_table_data_gfx11.json */
		case OP_SET_CONTEXT_REG: {
			uint32_t off = w[1] & 0xffffu;
			if (n < 3u || off + (n - 2u) > 0x400u)
				bad(c, "a SET_CONTEXT_REG outside the context space", i, w[1]);
			for (uint32_t k = 0; k + 2u < n; k++) {
				htile_diag(c, off + k, (uint32_t *)(uintptr_t)&w[2 + k]);
				wrote(c, op, off + k, w[2 + k]);
			}
			break;
		}
		case OP_COPY_DATA: {
			/* src_sel [3:0], dst_sel [11:8], count_sel [16] (64 bits); sid.h: 1 memory (source),
			 * 2 TC_L2, 5 immediate (source) or memory (destination), 9 the GPU clock */
			uint32_t ssel = w[1] & 0xfu, dsel = (w[1] >> 8) & 0xfu, bytes = (w[1] >> 16 & 1u) ? 8u : 4u;
			if (n != 6u)
				bad(c, "a COPY_DATA that is not 6 dwords", i, h);
			if (ssel == 1u || ssel == 2u)
				gpu(c, (uint64_t)w[2] | (uint64_t)w[3] << 32, bytes, "COPY_DATA source", i, h);
			else if (ssel != 5u && ssel != 9u)
				bad(c, "a COPY_DATA from a register, GDS or a counter (not seen yet: what it reads is not "
				    "checked)", i, w[1]);
			if (dsel == 2u || dsel == 5u) {
				gpu(c, (uint64_t)w[4] | (uint64_t)w[5] << 32, bytes, "COPY_DATA destination", i, h);
				if (c->copies < AGC_MAX_COPIES)
					c->copy[c->copies] = (struct agc_copy){ i, (uint64_t)w[4] | (uint64_t)w[5] << 32, bytes };
				c->copies++;
				/* the value is known when the source is immediate (dwords 2-3), a timestamp when it
				 * is the GPU clock, else what memory holds when the CP gets there */
				if (ssel == 9u)
					c->stamps++;
				else
					note_write(c, i, AGC_W_COPY_DATA, (uint64_t)w[4] | (uint64_t)w[5] << 32, (uint8_t)bytes,
						   ssel == 5u, bytes == 8u ? (uint64_t)w[2] | (uint64_t)w[3] << 32 : w[2], 0, 0, 0);
			} else
				bad(c, "a COPY_DATA to a register, GDS or another destination (not seen yet: what it "
				    "changes is not checked)", i, w[1]);
			break;
		}
		case OP_COND_WRITE: {
			/* function [2:0] (0-6), poll_space [4] (1 memory), write_space [9:8] (0 register, 1
			 * memory, 2 scratch) */
			if (n != 9u)
				bad(c, "a COND_WRITE that is not 9 dwords", i, h);
			if ((w[1] & 7u) == 7u)
				bad(c, "a COND_WRITE compare function 7 (not in the CP's enum)", i, w[1]);
			if (w[1] & 0x10u)
				gpu(c, (uint64_t)w[2] | (uint64_t)w[3] << 32, 4, "COND_WRITE poll", i, h);
			else
				bad(c, "a COND_WRITE that polls a register (not seen yet)", i, w[1]);
			if ((w[1] >> 8 & 3u) == 1u) {
				/* dword 8 the value written if the compare holds: the order the checks above
				 * read (2-3 the poll address, 4 the reference, 5 the mask, 6-7 the destination);
				 * not re-read in a source for this diagnostic */
				gpu(c, (uint64_t)w[6] | (uint64_t)w[7] << 32, 4, "COND_WRITE destination", i, h);
				note_write(c, i, AGC_W_COND_WRITE, (uint64_t)w[6] | (uint64_t)w[7] << 32, 4, true, w[8], 0, 0, 0);
			} else
				bad(c, "a COND_WRITE to a register or scratch (not seen yet: what it changes is not "
				    "checked)", i, w[1]);
			break;
		}
		case OP_ATOMIC_MEM: {
			/* sceAgcAcbAtomicMem, mesa's mec ATOMIC_MEM: atomic [6:0], command [11:8] (0 single
			 * pass, 1 loop until the compare is met, 2 wait for the write, 3 send and continue).
			 * The 64-bit operations have bit 5 set (mesa amd_cp_packets_gfx12.h V_1E1_GL2_OP_*:
			 * 39-57 and 103-121; the 32-bit ones 7-27 and 71-89; gfx11's table has no enum). */
			uint32_t cmd = (w[1] >> 8) & 0xfu;
			if (!c->queue) {
				/* S's ATOMIC_MEM ("The context-state operations"), nothing else; the library's
				 * own label, not listed among the buffer's writes */
				const struct agc_ctx_mem *m = ctx_mem();
				uint64_t src = n == 9u ? (uint64_t)w[4] | (uint64_t)w[5] << 32 : 0;
				if (!m || n != 9u || w[1] != 0x40000267u || ((uint64_t)w[2] | (uint64_t)w[3] << 32) != m->label_va ||
				    (src != 1u && src != 0x100000000ull) || w[6] || w[7] || w[8] != 6u)
					bad(c, "an ATOMIC_MEM in a graphics buffer other than a context-state operation's on the "
					    "library's label (only the compute form, sceAgcAcbAtomicMem, is written)", i, h);
				c->ctx_pushed = src == 1u;
				break;
			}
			if (n != 9u)
				bad(c, "an ATOMIC_MEM that is not 9 dwords", i, h);
			if (cmd == 1u)
				bad(c, "an ATOMIC_MEM that loops until its compare is met (a wait on the GPU the "
				    "hang report does not name)", i, w[1]);
			if (cmd > 3u)
				bad(c, "an ATOMIC_MEM command past 3 (not in the CP's enum)", i, w[1]);
			uint64_t at = (uint64_t)w[2] | (uint64_t)w[3] << 32;
			if (at >= AGC_WORKLOAD_TABLE && at < AGC_WORKLOAD_TABLE + 8u * 32u)
				bad(c, "an ATOMIC_MEM on the console's workload table (sceAgcAcbSetWorkload*: the "
				    "system's memory, which Ariel does not map)", i, w[2]);
			gpu(c, at, (w[1] & 0x20u) ? 8u : 4u, "ATOMIC_MEM", i, h);
			note_write(c, i, AGC_W_ATOMIC_MEM, at, (w[1] & 0x20u) ? 8u : 4u, true,
				   (uint64_t)w[4] | (uint64_t)w[5] << 32, (uint8_t)(w[1] & 0x7fu), 0, 0);
			break;
		}
		case OP_REWIND:
			/* valid [31]: the CP waits at a REWIND until it is set; who would set a clear one later
			 * is not known to the census, and a wait nobody ends hangs the ring */
			if (n != 2u)
				bad(c, "a REWIND that is not 2 dwords", i, h);
			if (!(w[1] >> 31))
				bad(c, "a REWIND whose VALID bit is clear (the census does not know who sets it)", i,
				    w[1]);
			break;
		default:
			bad(c, "an opcode Ariel's libSceAgc does not write", i, h);
		}
		i += n;
	}
	end_piece(c, p + dw, -1, dw, 0);        /* this buffer's open piece (the last one chained to) */
}

/* walks the buffer handed over [p, p + dw) and every buffer it jumps to (see walk_buf) */
static void walk(const uint32_t *p, uint32_t dw, struct census *c)
{
	c->index_size = 2;
	pthread_once(&g_nop_work_once, nop_work_read);
	c->nop_work = g_nop_work;
	c->cut_waits = __atomic_load_n(&g_cut_waits, __ATOMIC_RELAXED);
	/* the first tessellated draw's dump (tess_dump) keeps the uconfig values; only a graphics walk
	 * before the run's first tessellated draw (a title that never tessellates keeps them in every
	 * walk: at most AGC_MAX_UC pairs, the uconfig writes only) */
	c->tess_watch = !c->queue && !__atomic_load_n(&g_tess_draws, __ATOMIC_RELAXED);
	if (c->queue) {
		walk_buf(p, dw, c, 0);
		return;
	}
	/* the label's model, carried from one graphics buffer to the next in the order they are walked */
	pthread_mutex_lock(&g_ctx_lock);
	c->ctx_pushed = g_ctx_pushed;
	walk_buf(p, dw, c, 0);
	g_ctx_pushed = c->ctx_pushed;
	pthread_mutex_unlock(&g_ctx_lock);
}

static const char *op_name(unsigned op)
{
	switch (op) {
	case OP_NOP: return "NOP";
	case OP_DISPATCH_DIRECT: return "DISPATCH_DIRECT";
	case OP_DRAW_INDEX_2: return "DRAW_INDEX_2";
	case OP_DRAW_INDEX_AUTO: return "DRAW_INDEX_AUTO";
	case OP_NUM_INSTANCES: return "NUM_INSTANCES";
	case OP_WRITE_DATA: return "WRITE_DATA";
	case OP_WAIT_REG_MEM: return "WAIT_REG_MEM";
	case OP_EVENT_WRITE: return "EVENT_WRITE";
	case OP_RELEASE_MEM: return "RELEASE_MEM";
	case OP_ACQUIRE_MEM: return "ACQUIRE_MEM";
	case OP_LOAD_SH_REG_INDEX: return "LOAD_SH_REG_INDEX";
	case OP_LOAD_UCONFIG_REG_INDEX: return "LOAD_UCONFIG_REG_INDEX";
	case OP_SET_SH_REG: return "SET_SH_REG";
	case OP_SET_UCONFIG_REG: return "SET_UCONFIG_REG";
	case OP_SET_UCONFIG_REG_INDEX: return "SET_UCONFIG_REG_INDEX";
	case OP_WAIT_REG_MEM64: return "WAIT_REG_MEM64";
	case OP_LOAD_CONTEXT_REG_INDEX: return "LOAD_CONTEXT_REG_INDEX";
	case OP_SET_CONTEXT_REG: return "SET_CONTEXT_REG";
	case OP_COPY_DATA: return "COPY_DATA";
	case OP_COND_WRITE: return "COND_WRITE";
	case OP_REWIND: return "REWIND";
	case OP_ATOMIC_MEM: return "ATOMIC_MEM";
	case OP_MEM_SEMAPHORE: return "MEM_SEMAPHORE";
	case OP_CLEAR_STATE: return "CLEAR_STATE";
	case OP_CONTEXT_CONTROL: return "CONTEXT_CONTROL";
	case OP_SET_PREDICATION: return "SET_PREDICATION";
	case OP_DRAW_INDEX_MULTI_INST: return "DRAW_INDEX_MULTI_INST";
	}
	return "?";
}

/* A color target of the buffer whose base is a registered display buffer: its CB registers, once
 * per slot, for the scanout (what the display engine must read: the swizzle mode and the DCC
 * settings the title renders with). Context dword offsets from 0x28000, gfx10.json: CB_COLORn_BASE
 * 0x318 + 0xf n, then PITCH, SLICE, VIEW (0x31b), INFO (0x31c), ATTRIB (0x31d), DCC_CONTROL
 * (0x31e), ..., DCC_BASE (0x325); CB_COLORn_BASE_EXT 0x390 + n, DCC_BASE_EXT 0x3a8 + n,
 * ATTRIB2 0x3b0 + n, ATTRIB3 0x3b8 + n. */
static uint64_t g_target_data[16], g_target_dcc[16], g_target_meta[16];

/* the bytes of each display buffer's DCC (from the CB's DCC base) and of its registered metadata,
 * as the CPU sees them now (ariel-run --run-for's summary): does the title write the metadata? */
static void bytes_at(const char *what, int slot, uint64_t va, size_t n)
{
	const uint8_t *p = (const uint8_t *)(uintptr_t)va;
	size_t zero = 0, ff = 0;
	for (size_t i = 0; i < n; i++)
		zero += p[i] == 0, ff += p[i] == 0xff;
	printf("[run] display buffer %d %s at %#" PRIx64 ", first %zu bytes: %zu zero, %zu 0xff, %zu other; "
	       "starts %02x %02x %02x %02x %02x %02x %02x %02x\n", slot, what, va, n, zero, ff, n - zero - ff, p[0], p[1],
	       p[2], p[3], p[4], p[5], p[6], p[7]);
}

/* every DCC key value of [va, va + n): how many bytes have each value (the keys' kinds: AnyPS5
 * BufferFill.cpp:153-158 names 0x00 / 0x40 / 0x80 / 0xc0 the four clear codes, 0x20 the register
 * clear, 0xff uncompressed; other values are compressed blocks) */
static void keys_at(int slot, uint64_t va, size_t n)
{
	const uint8_t *p = (const uint8_t *)(uintptr_t)va;
	size_t count[256] = { 0 };
	for (size_t i = 0; i < n; i++)
		count[p[i]]++;
	char line[1024];
	int len = snprintf(line, sizeof line, "[run] display buffer %d DCC keys at %#" PRIx64 " (%zu bytes):", slot, va, n);
	for (unsigned v = 0; v < 256 && len < (int)sizeof line - 24; v++)
		if (count[v])
			len += snprintf(line + len, sizeof line - len, " %02x x%zu", v, count[v]);
	printf("%s\n", line);
}

void ariel_agc_submit_report_targets(void)
{
	for (int s = 0; s < 16; s++)
		if (g_target_dcc[s] && g_target_meta[s]) {
			bytes_at("data", s, g_target_data[s], 0xc000);
			bytes_at("DCC (the CB's)", s, g_target_dcc[s], 0xc000);
			bytes_at("metadata (registered)", s, g_target_meta[s], 0xc000);
			/* the whole frame: 1920 x 1152 texels of 4 bytes (the title's 0x870000-byte block),
			 * texels other than black opaque (00 00 00 ff) and their distinct colors (first 8) */
			const uint32_t *t = (const uint32_t *)(uintptr_t)g_target_data[s];
			size_t other = 0;
			uint32_t seen[8];
			unsigned nseen = 0;
			for (size_t i = 0; i < 0x870000u / 4u; i++)
				if (t[i] != 0xff000000u) {
					other++;
					bool known = false;
					for (unsigned k = 0; k < nseen; k++)
						known |= seen[k] == t[i];
					if (!known && nseen < 8)
						seen[nseen++] = t[i];
				}
			printf("[run] display buffer %d data: %zu of %u texels not black opaque; colors:", s, other,
			       0x870000u / 4u);
			for (unsigned k = 0; k < nseen; k++)
				printf(" %08x", seen[k]);
			printf("\n");
			if (g_target_meta[s] > g_target_dcc[s] && g_target_meta[s] - g_target_dcc[s] <= 0x100000u)
				keys_at(s, g_target_dcc[s], (size_t)(g_target_meta[s] - g_target_dcc[s]));
			keys_at(s, g_target_meta[s], 0xd000);
		}
}

static void print_targets(const struct census *c)
{
	static uint32_t printed;
	for (unsigned t = 0; t < 8; t++) {
		uint32_t b = 0x318u + 0xfu * t;
		if (!c->cx[b])
			continue;
		uint64_t va = (uint64_t)c->cx_val[b] << 8 | (c->cx[0x390u + t] ? (uint64_t)(c->cx_val[0x390u + t] & 0xffu) << 40 : 0);
		int handle;
		uint64_t meta;
		int slot = ariel_videoout_slot_at(va, &handle, &meta);
		if (slot < 0 || (__atomic_fetch_or(&printed, 1u << slot, __ATOMIC_RELAXED) & (1u << slot)))
			continue;
		uint64_t dcc = (uint64_t)c->cx_val[b + 0xdu] << 8 |
			       (c->cx[0x3a8u + t] ? (uint64_t)(c->cx_val[0x3a8u + t] & 0xffu) << 40 : 0);
		if (slot < 16 && c->cx[b + 0xdu])
			g_target_data[slot] = va, g_target_dcc[slot] = dcc, g_target_meta[slot] = meta;
		printf("[agcdriver] SubmitDcb: color target %u = display buffer %d of port %d (%#" PRIx64 ", metadata %#"
		       PRIx64 "): VIEW %#x INFO %#x ATTRIB %#x DCC_CONTROL %#x ATTRIB2 %#x ATTRIB3 %#x, DCC base %#" PRIx64
		       " (%s)\n", t, slot, handle, va, meta, c->cx_val[b + 3u], c->cx_val[b + 4u], c->cx_val[b + 5u],
		       c->cx_val[b + 6u], c->cx_val[0x3b0u + t], c->cx_val[0x3b8u + t], dcc,
		       c->cx[b + 0xdu] ? (dcc == meta ? "= the metadata" : "NOT the metadata") : "not written here");
	}
}

unsigned ariel_agc_submit_check_htile;

/*
 * The internal register defaults (sdk/PROPOSAL-htile-surface.md 2B). On the console sceAgcInit
 * builds the public and the internal defaults of the title's version and the driver receives both
 * through sceAgcDriverNotifyDefaultStates (OpenAGC 3c7e807 src/game_compat.c:588-598,
 * driver_sony_exports.c:164-171, that call only: the groups are agc_regdefs.c's); what the driver does with them is not known. Ariel assumes it
 * makes them the state each title buffer starts from (docs/PS5-ALIGNMENT.md), so they are written
 * after the system preamble (amendment 1, A1 A): the context bank (bank 0, dword offsets from
 * 0x28000) with SET_CONTEXT_REG, then the SH bank (bank 1, from 0xB000) with SET_SH_REG, then the
 * uconfig bank (bank 2, from 0x30000) with SET_UCONFIG_REG, each in table order. Bank 3, the config space
 * (from 0x8000), is skipped: Ariel never sends it (research/clean-room/agc-defaults.md section 2).
 * A compute queue (amendment 1, A2 A) gets only the SH registers Mesa's gfx10.json names COMPUTE_*:
 * SH offsets 0x200-0x27f hold the 65 COMPUTE_* registers and nothing else (Mesa 26.2.6
 * src/amd/registers/gfx10.json); SPI_SHADER_* and GE_PC_ALLOC mean nothing to a dispatch.
 * Context / SH / uconfig (compute): version 7 3 / 15 / 0 (9), without PA_SC_NGG_MODE_CNTL, which keeps
 * the preamble's word (0x200, the one the other versions' group holds); version 8 4 / 15 / 0 (9); version
 * 10 (also 12's) 9 / 15 / 1 (9), with DB_HTILE_SURFACE 0x00040000; version 11 (also 13's) 8 / 12 / 1 (8).
 */
#define AGC_SH_COMPUTE_FIRST 0x200u     /* COMPUTE_DISPATCH_INITIATOR */
#define AGC_SH_COMPUTE_END   0x280u     /* past the last COMPUTE_* SH register */

int ariel_agc_internal_regs(struct ariel_cmdbuf *cb, int version, bool compute, unsigned counts[3])
{
	unsigned n, written = 0;
	const struct agc_def_group *g = agc_internal_groups(version, &n);
	counts[0] = counts[1] = counts[2] = 0;
	for (unsigned bank = 0; bank < 3; bank++) {
		if (compute && bank != 1)
			continue;
		for (unsigned i = 0; i < n; i++) {
			if (g[i].space != bank)
				continue;
			for (unsigned k = 0; k < g[i].count; k++) {
				uint32_t off = g[i].regs[k].offset;
				const uint32_t *v = &g[i].regs[k].value;
				bool ok;
				if (bank == 0) {
					ok = off < 0x400u &&    /* the context space is 0x400 dwords */
					     ariel_cmd_set_context_regs(cb, 0x28000u + 4u * off, v, 1);
				} else if (bank == 1) {
					if (compute && (off < AGC_SH_COMPUTE_FIRST || off >= AGC_SH_COMPUTE_END))
						continue;
					ok = off < 0x400u &&    /* the SH space is 0x400 dwords */
					     ariel_cmd_set_sh_regs(cb, 0xB000u + 4u * off, v, 1);
				} else {
					ok = off < 0x4000u &&   /* the uconfig space is 0x4000 dwords */
					     ariel_cmd_set_uconfig_regs(cb, 0x30000u + 4u * off, v, 1);
				}
				if (!ok)
					return -1;
				counts[bank]++;
				written++;
			}
		}
	}
	return (int)written;
}

/*
 * The set-up PIXEL_PIPE_STAT_DUMP (sceAgcDcbEventWrite 0x39) needs: one EVENT_WRITE of
 * PIXEL_PIPE_STAT_CONTROL (0x38, index 1, nvd.h), then a 64-bit word: COUNTER_ID bits 3-8,
 * STRIDE 9-10 (2: 128 bits), INSTANCE_EN from bit 11, one bit per render backend (mesa sid.h
 * PIXEL_PIPE_STATE_CNTL_*). PAL (MIT, c5e80007 gfx9QueueContexts.cpp WriteUniversalPreamble) writes
 * it in the preamble of every graphics queue, GFX10 included, with count 0, 128 bits and the enabled
 * backends; mesa on GFX11 only (ac_cmdbuf.c). The titles never write it (title I's Dcb event types
 * are all immediates), so on the PS5 the system must; its words are not known. Title I reads 16
 * pairs of 64 bits, 128 bits apart: this stride and all 16 backends of the BC-250.
 */
bool ariel_agc_pixel_pipe_stat(struct ariel_cmdbuf *cb, uint32_t rb_mask)
{
	const uint64_t word = 0u << 3 | 2u << 9 | (uint64_t)rb_mask << 11;
	uint32_t *p = ariel_cmd_reserve(cb, 4);
	if (!p)
		return false;
	p[0] = PM4_PKT3(OP_EVENT_WRITE, 2);
	p[1] = 1u << 8 | 0x38u;
	p[2] = (uint32_t)word;
	p[3] = (uint32_t)(word >> 32);
	return true;
}

/* for the tests: walk and check without stopping at the end, as a buffer of `queue` (0 graphics) */
void ariel_agc_submit_check_queue(uint32_t queue, const uint32_t *p, uint32_t dw, unsigned *packets, unsigned *flips)
{
	struct census c;
	memset(&c, 0, sizeof c);
	c.queue = queue;
	c.htile_diag = ariel_agc_diag_htile();
	walk(p, dw, &c);
	tess_list_put(c.tess_list);
	census_free(&c);
	*packets = c.packets;
	*flips = c.flips;
	ariel_agc_submit_check_htile = c.htile_cleared;
}

unsigned ariel_agc_submit_check_copies(uint32_t queue, const uint32_t *p, uint32_t dw, struct agc_copy *out)
{
	struct census c;
	memset(&c, 0, sizeof c);
	c.queue = queue;
	c.htile_diag = queue ? AGC_DIAG_HTILE_NONE : ariel_agc_diag_htile();
	walk(p, dw, &c);
	tess_list_put(c.tess_list);
	census_free(&c);
	memcpy(out, c.copy, sizeof c.copy);
	return c.copies;
}

unsigned ariel_agc_submit_check_writes(uint32_t queue, const uint32_t *p, uint32_t dw, struct agc_write *out,
				       unsigned *timestamps)
{
	struct census c;
	memset(&c, 0, sizeof c);
	c.queue = queue;
	c.htile_diag = queue ? AGC_DIAG_HTILE_NONE : ariel_agc_diag_htile();
	walk(p, dw, &c);
	tess_list_put(c.tess_list);
	census_free(&c);
	memcpy(out, c.write, sizeof c.write);
	*timestamps = c.stamps;
	return c.writes;
}

void ariel_agc_submit_check(const uint32_t *p, uint32_t dw, unsigned *packets, unsigned *flips)
{
	ariel_agc_submit_check_queue(0, p, dw, packets, flips);
}

/*
 * ARIEL_AGC_NOP_DRAWS="LO:HI[:MIN_DWORDS]" (a diagnosis, not the console's way; decimal, read once):
 * in every graphics buffer handed over of at least MIN_DWORDS dwords (default 30000), each draw
 * packet whose header lies at a dword index in [LO, HI] becomes a NOP of the same length, so a
 * hang among a buffer's draws can be bisected on the board. The draws are the walk's: mesa sid.h
 * PKT3_DRAW_INDIRECT 0x24, PKT3_DRAW_INDEX_INDIRECT 0x25, PKT3_DRAW_INDEX_2 0x27,
 * PKT3_DRAW_INDIRECT_MULTI 0x2C, PKT3_DRAW_INDEX_AUTO 0x2D, PKT3_DRAW_INDEX_OFFSET_2 0x35,
 * PKT3_DRAW_INDEX_INDIRECT_MULTI 0x38, and the console's DRAW_INDEX_MULTI_INST 0x3a (agc_cb.c); no
 * dispatch. The NOP: sid.h PKT3(PKT3_NOP 0x10, count, 0) with the draw's own count field, so the
 * CP skips the body as it lies (a NOP of num_dw dwords is PKT3(PKT3_NOP, num_dw - 2, 0): mesa
 * src/amd/vulkan/winsys/amdgpu/radv_amdgpu_cs.c:341, src/gallium/winsys/amdgpu/drm/amdgpu_cs.cpp:370). Done
 * before the walk, so the census, the shader and target checks and the tessellation list see no
 * draw there. Written into the title's memory: the buffer goes to the GPU where it lies (no copy
 * exists to change instead) and is not restored; a title that hands the same buffer over again
 * finds its draws already NOPs (0 replaced then, not logged). Only the buffer handed over: a draw
 * in a jump's target is not touched (its dword index is not this buffer's). A draw is left alone
 * (and counted in the line) when the NOP would not be one to the walk or the CP: a count of
 * 0x3fff (sid.h PKT3_NOP_PAD, header only) or a first body word that is Ariel's flip or
 * rendering-wait mark (agc_private.h).
 */
static pthread_once_t g_nop_once = PTHREAD_ONCE_INIT;
static struct { bool on; uint32_t lo, hi, min_dw; } g_nop;

static bool nop_number(const char **s, uint32_t *v)
{
	uint64_t x = 0;
	const char *p = *s;
	if (*p < '0' || *p > '9')
		return false;
	for (; *p >= '0' && *p <= '9'; p++)
		if ((x = x * 10u + (uint64_t)(*p - '0')) > 0xffffffffull)
			return false;
	*s = p;
	*v = (uint32_t)x;
	return true;
}

static void nop_draws_read(void)
{
	const char *e = getenv("ARIEL_AGC_NOP_DRAWS"), *s = e;
	if (!e || !*e)
		return;
	uint32_t lo, hi, min_dw = 30000u;
	bool ok = nop_number(&s, &lo) && *s++ == ':' && nop_number(&s, &hi) && lo <= hi;
	if (ok && *s == ':')
		ok = (s++, nop_number(&s, &min_dw));
	if (!ok || *s) {
		printf("[agc] ARIEL_AGC_NOP_DRAWS: malformed value \"%s\" (LO:HI[:MIN_DWORDS], decimal dword indexes, "
		       "LO <= HI): ignored\n", e);
		return;
	}
	g_nop.lo = lo, g_nop.hi = hi, g_nop.min_dw = min_dw;
	g_nop.on = true;
	printf("[agc] ARIEL_AGC_NOP_DRAWS is set (a diagnosis, not the console's way): the draws at dwords %u..%u of "
	       "every graphics buffer of at least %u dwords become NOPs\n", lo, hi, min_dw);
}

static bool nop_is_draw(uint32_t op)
{
	return op == OP_DRAW_INDIRECT || op == OP_DRAW_INDEX_INDIRECT || op == OP_DRAW_INDEX_2 ||
	       op == OP_DRAW_INDIRECT_MULTI || op == OP_DRAW_INDEX_AUTO || op == OP_DRAW_INDEX_OFFSET_2 ||
	       op == OP_DRAW_INDEX_INDIRECT_MULTI || op == OP_DRAW_INDEX_MULTI_INST;
}

/* the draw or dispatch at w made a NOP of the same length; false, and left alone, when that NOP would
 * read as a pad (count 0x3fff) or as Ariel's flip or rendering-wait mark */
static bool nop_header(uint32_t *w)
{
	if (((w[0] >> 16) & 0x3fffu) == 0x3fffu || w[1] == AGC_FLIP_MAGIC || w[1] == AGC_WAIT_MAGIC)
		return false;
#if AGC_NOP_DRAWS_MUTATION != 1         /* control (make check, m36): the draw left as it is */
	w[0] = 0xc0000000u | (w[0] & 0x3fff0000u) | OP_NOP << 8;
#endif
	return true;
}

unsigned ariel_agc_nop_draws(uint32_t *p, uint32_t dw, unsigned nth)
{
	static unsigned said;
	pthread_once(&g_nop_once, nop_draws_read);
	if (!g_nop.on)
		return 0;
	if (dw < g_nop.min_dw)
		return 0;
	unsigned done = 0, left = 0;
	for (uint32_t i = 0; i < dw && i <= g_nop.hi;) {
		uint32_t h = p[i];
		if (h == NOP_PAD) {
			i++;
			continue;
		}
		uint32_t n = ((h >> 16) & 0x3fffu) + 2u;
		if (h >> 30 != 3u || n > dw - i)
			break;                  /* the walk stops on it */
		if (i >= g_nop.lo && nop_is_draw((h >> 8) & 0xffu)) {
			if (nop_header(&p[i]))
				done++;
			else
				left++;
		}
		i += n;
	}
	/* each of the first 8 buffers it changed, then each 1000th (a title hands over one a frame) */
	if (done || left) {
		unsigned k = __atomic_add_fetch(&said, 1u, __ATOMIC_RELAXED);
		if (k <= 8u || k % 1000u == 0u) {
			printf("[agc] ARIEL_AGC_NOP_DRAWS: buffer #%u: %u draw(s) in dwords %u..%u replaced by NOP (diagnostic)",
			       nth, done, g_nop.lo, g_nop.hi);
			if (left)
				printf("; %u left as draws (a NOP there would read as a pad or as Ariel's flip or wait mark)", left);
			printf("\n");
		}
	}
	return done;
}

/* ARIEL_AGC_NOP_WORK after a buffer's walk: the count, for the buffers ARIEL_AGC_NOP_DRAWS's line is
 * printed for */
static void nop_work_report(const struct census *c, unsigned nth)
{
	static unsigned said;
	if (!c->nops[0] && !c->nops[1])
		return;
	unsigned k = __atomic_add_fetch(&said, 1u, __ATOMIC_RELAXED);
	if (k <= 8u || k % 1000u == 0u)
		printf("[agc] ARIEL_AGC_NOP_WORK: %s buffer #%u: %u draw(s) and %u dispatch(es) replaced by NOP (diagnostic)\n",
		       c->queue ? "compute" : "graphics", nth, c->nops[0], c->nops[1]);
}

/* ARIEL_AGC_NOP_WORK after a buffer's walk: a copy of its runs, Ariel's own changes included (the walk
 * makes them all: nop_header, htile_diag), for nop_work_same */
static uint32_t *nop_work_accept(const struct census *c)
{
	const struct piece *pc = c->piece_heap ? c->piece_heap : c->piece_small;
	size_t n = 0;
	for (unsigned p = 0; p < c->npieces; p++)
		n += pc[p].dw;
	uint32_t *a = malloc((n + 1u) * 4u);
	if (!a)
		bad(c, "ARIEL_AGC_NOP_WORK: no memory for the copy of the buffer's packets", 0, (uint32_t)n);
	n = 0;
	for (unsigned p = 0; p < c->npieces; n += pc[p++].dw)
		memcpy(a + n, (const void *)(uintptr_t)pc[p].va, pc[p].dw * 4ull);
	return a;
}

/* ARIEL_DIAG_HTILE in the run's log: the first buffer it touched, then each 10000th buffer */
static void diag_report(const struct census *c, unsigned nth)
{
	static unsigned cleared, said;
	if (!c->htile_diag)
		return;
	unsigned all_c = __atomic_add_fetch(&cleared, c->htile_cleared, __ATOMIC_RELAXED);
	bool first = (c->htile_cleared || nth == 1) && !__atomic_exchange_n(&said, 1u, __ATOMIC_RELAXED);
	if (!first && nth % 10000u)
		return;
	printf("[diag] ARIEL_DIAG_HTILE=off (not the console's way): buffer #%u, DB_Z_INFO.TILE_SURFACE_ENABLE "
	       "cleared in %u value(s) so far\n", nth, all_c);
}

/* ------------------------------------------------------------ the queue and its worker */

#define QUEUE_LEN       8
#define CUT_TIMEOUT_NS  2000000000ull
#ifndef LOGGED                          /* system/cq_probe.c alone sets more: its cases hand over five */
#define LOGGED          3               /* buffers whose census and completion are printed */
#endif

struct job {
	uint64_t va;
	uint32_t dw, serial;
	uint32_t queue;                 /* 0 graphics, else the title's compute queue */
	unsigned ncuts;                 /* its cuts; their GPU slots restart at 0 in each part (next_part) */
	struct cut *cuts;               /* cut_small of its place in the queue, or the census's heap table,
					 * the job's since enqueue; the worker frees it */
	struct cut cut_small[AGC_SMALL_CUTS];
	unsigned memwaits;              /* its WAIT_REG_MEMs on memory, the first AGC_MAX_WAITS kept */
	struct agc_memwait wait[AGC_MAX_WAITS];
	unsigned copies;                /* its COPY_DATAs into memory, the first AGC_MAX_COPIES kept */
	struct agc_copy copy[AGC_MAX_COPIES];
	unsigned writes, writes_lost, stamps;   /* the locations it writes (census, note_write) */
	struct agc_write write[AGC_MAX_WRITES];
	unsigned npieces;               /* its runs in the CP's order, each followed by its cut, if any */
	struct piece *pieces;           /* as cuts */
	struct piece piece_small[AGC_SMALL_PIECES];
	bool save;                      /* a compute buffer of more than one job (save_points): the GPU keeps what it reads */
	unsigned save_from;             /* its first piece so kept: those before are the opening (save_points) */
	unsigned ntess;                 /* its tessellated draws (census), the first AGC_MAX_TESS kept */
	unsigned tess_list;             /* in g_tess_lists[tess_list - 1] (0: none); given back by the worker */
	unsigned njumps;                /* a graphics buffer's jumps (census), the first AGC_MAX_JUMPS kept */
	struct agc_jump jump[AGC_MAX_JUMPS];
	uint32_t *accepted;             /* ARIEL_AGC_NOP_WORK: the runs' dwords, one after the other, as the walk
					 * left them (nop_work_accept); else NULL. The worker frees it */
};

/*
 * One ordered stream of the title's buffers and the worker that carries it out: the graphics queue
 * (SubmitDcb, queue 0) and each compute queue the title submits on (SubmitAcb, 0x20..0x58), its
 * worker made on its first buffer (sdk/PROPOSAL-compute-queue/proposal.md 2A): a compute buffer held at a
 * WAIT_REG_MEM holds neither the graphics worker nor another queue's. Serials count per queue.
 */
struct subq {
	uint32_t queue;
	struct job q[QUEUE_LEN];
	unsigned head, n, serial;
	bool up, busy;
	/* for the report (W4-a, "The waits carried on the CPU"): the last serial carried out, the title
	 * threads waiting for room in the queue, whether the worker holds the first buffer at a wait
	 * carried on the CPU (nothing of it on the GPU): that wait and since when */
	unsigned done, submitters;
	bool held;
	struct agc_memwait hold;
	uint64_t hold_t0;
	/* the first cut of the first buffer whose wait carried on the CPU is still to be read: the cuts
	 * before it are past (their labels no longer read), so an unmap of their labels is the title's
	 * right (ariel_agc_submit_names). Set to 0 when the worker takes a buffer, to k + 1 once its wait
	 * at cut k held; both under g_qlock */
	unsigned next_hold;
	/* the GL2 write-back job (amendment 3, "The GL2 write-back" below): one handed over and its fence
	 * not yet seen signaled, its sequence and when its hand-over returned, and whether it was handed
	 * over in an earlier hold (wb_out survives a hold's end: the next hold starts with it); in the
	 * current (or last) hold, how many were handed over and how many of those seen signaled (one
	 * from an earlier hold is in neither); the last buffer whose hold a write-back line named. The
	 * queue's worker writes them; the reports of other threads read them with __atomic loads, wb_out
	 * stored with release after the others (see wb_state) */
	bool wb_out, wb_prev;
	uint64_t wb_seq, wb_t;
	/* fix A (ariel_agc_submit_settle_stop): the worker's kernel thread id, written once before its
	 * first buffer (a stop compares the caller's gettid with it: no TLS in the loader, Makefile), and
	 * the fence of its last submission. Fix B (settle_kernel): that fence, its buffer's serial and the
	 * last fence the worker saw signaled are read by the stopping thread too: the worker stores
	 * last_seq and last_serial, then seq_set with release; seq_seen with release */
	pid_t tid;
	uint64_t last_seq, seq_seen;
	uint32_t last_serial;
	uint32_t submitting;    /* fix B: between final_gate and fence_set (a submission in flight) */
	uint32_t wb_giving;     /* the same for a write-back (wb_step): settle_kernel waits for it too */
	bool seq_set;
	uint32_t wb_q;          /* where the outstanding one went: AGC_WB_SYSTEM_VM (amendment 4) or this queue */
	unsigned wb_n, wb_seen;
	unsigned wb_said;
	/* the value the marks and gates of the queue's last part wrote (part_value): one per part, so a
	 * slot that an earlier part of the same buffer used never reads as this part's */
	uint32_t mark_value;
};

static pthread_mutex_t g_qlock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_qcv = PTHREAD_COND_INITIALIZER;
static struct subq g_gfx;
static struct subq g_cq[AGC_CQ_END - AGC_CQ_FIRST];
/* the run is ending (ariel_agc_submit_settle): no buffer is queued any more, a title thread that
 * submits waits until the exit */
static bool g_closing;

static struct subq *subq_of(uint32_t queue)
{
	return queue ? &g_cq[queue - AGC_CQ_FIRST] : &g_gfx;
}

static uint64_t now_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

/* fix B (settle_kernel): set once an exit waits for the kernel to time out a job still on a ring;
 * from then on no worker hands anything more to the kernel (no job, no write-back): the set of
 * fences waited for is closed, and no job of the title re-arms a ring's timeout */
static uint32_t g_final;

/* fix B: a worker about to hand a job to the kernel. It marks the submission in flight, then reads
 * g_final (both seq_cst; settle_kernel stores g_final, then reads every queue's mark): either the
 * worker sees g_final and waits here until the exit (it holds no lock here), or the exit sees the
 * mark and waits for fence_set before it lists the fences, so no job is handed over unseen */
static void final_gate(struct subq *sq)
{
	__atomic_store_n(&sq->submitting, 1u, __ATOMIC_SEQ_CST);
	if (!__atomic_load_n(&g_final, __ATOMIC_SEQ_CST))
		return;
	__atomic_store_n(&sq->submitting, 0u, __ATOMIC_SEQ_CST);
	for (;;) {
		struct timespec s = { 1, 0 };
		nanosleep(&s, NULL);
	}
}

/* the worker's last submission: its fence and its buffer (read by a stop, fix B); the submission no
 * longer in flight (a refused one clears the mark itself before its stop, so no other thread's
 * exit waits the bound for it) */
static void fence_set(struct subq *sq, const struct job *j, uint64_t seq)
{
	__atomic_store_n(&sq->last_seq, seq, __ATOMIC_RELAXED);
	__atomic_store_n(&sq->last_serial, j->serial, __ATOMIC_RELAXED);
	__atomic_store_n(&sq->seq_set, true, __ATOMIC_RELEASE);
	__atomic_store_n(&sq->submitting, 0u, __ATOMIC_RELEASE);
}

/*
 * The graphics buffer on the GPU now (C2, 2026-11-13): its serial and its gates (bit k: the cut in slot
 * k is a rendering wait). Any stop opens them first (ariel_agc_submit_open_gates, from job_stop and the
 * loader's ariel_stop and fault handler): a process that exits with the CP at a gate only the
 * worker opens leaves the ring waiting until the kernel times it out and resets it
 * (docs/BOARD-FACTS/hardware-ngg-cp-shaders.md, 2026-11-09). A gate opened before the CP reaches it is passed: the buffer
 * runs to its fence. Lock-free, for the fault handler. ariel_agc_submit_exiting (M1, ariel-run's
 * close handler) opens them too, and every later buffer's before its submission (run_job).
 */
static uint32_t g_inflight_serial;     /* the value of the part in flight (part_value), not its serial */
static uint32_t g_inflight_gates;       /* the slots to look at in g_gate_bits (0: no gate) */
static uint32_t g_gate_bits[AGC_MAX_SLOTS / 32u];      /* bit k: slot k is a gate; written while the count is 0 */

/* the gates of the part about to be submitted: g_gate_bits[] filled up to its slot n */
static void publish_gates(uint32_t value, unsigned n)
{
	__atomic_store_n(&g_inflight_serial, value, __ATOMIC_SEQ_CST);
	__atomic_store_n(&g_inflight_gates, n, __ATOMIC_SEQ_CST);
}

void ariel_agc_submit_open_gates(void)
{
	uint32_t n = __atomic_load_n(&g_inflight_gates, __ATOMIC_SEQ_CST);
	uint32_t serial = __atomic_load_n(&g_inflight_serial, __ATOMIC_SEQ_CST);
	if (!n)
		return;
	const struct agc_gpu_ops *g = ariel_agc_gpu();
	for (unsigned k = 0; k < n; k++)
		if (__atomic_load_n(&g_gate_bits[k / 32u], __ATOMIC_RELAXED) >> (k % 32u) & 1u)
			g->open_gate(k, serial);
}

static uint32_t g_exiting;

void ariel_agc_submit_exiting(void)
{
	__atomic_store_n(&g_exiting, 1u, __ATOMIC_SEQ_CST);
	ariel_agc_submit_open_gates();
}

/* why the kernel refused a submission (libdrm answers -errno): -ECANCELED is the context's
 * generation no longer matching the job's (linux master amdgpu_cs.c amdgpu_cs_pass1(), its only
 * -ECANCELED), which the SDK reports as a context lost in an earlier GPU reset (sdk/src/device.c
 * ariel_submit_gfx()); that reading is the SDK's, not checked against the generation's source */
static const char *submit_refused(int r)
{
	return r == -ECANCELED ? "the kernel refused the submission: the context is no longer current (-ECANCELED, "
				 "likely an earlier GPU reset; look at the kernel's messages)"
			       : "the kernel refused the submission";
}

static void job_stop(const struct job *j, const char *what, long long v)
{
	ariel_agc_submit_open_gates();
	char msg[320];
	if (j->queue)
		snprintf(msg, sizeof msg, "sceAgcDriverSubmitAcb: queue %#x, buffer #%u (%u dwords at %#" PRIx64 "): %s "
			 "(%lld)\n", j->queue, j->serial, j->dw, j->va, what, v);
	else
		snprintf(msg, sizeof msg, "sceAgcDriverSubmitDcb: buffer #%u (%u dwords at %#" PRIx64 "): %s (%lld)\n",
			 j->serial, j->dw, j->va, what, v);
	ariel_stop(msg);
}

/* the value at va for a report line (the stop's and the fences'): "%#x", or why there is none. Read
 * with ariel_mem_peek (mem_peek.h), so a label the title has since unmapped never faults inside the
 * report (sdk/PROPOSAL-vm-unmap-sync/proposal.md, "Not covered by B1"). The worker's own reads of a
 * CPU-carried wait (hold_poll) stay direct: B1 stops their unmap. Its callers' buffers are
 * AGC_NOW_LEN bytes: the longest text, AGC_NOW_EIO's 62 and the NUL, fits. */
#define AGC_NOW_EIO "not readable: EIO, no mapping or the mapping could not be read"
#if AGC_NOW_MUTATION == 1               /* control (make check, m32): the 32 bytes that cut the EIO text */
#define AGC_NOW_LEN 32
#else
#define AGC_NOW_LEN 64
_Static_assert(sizeof AGC_NOW_EIO <= AGC_NOW_LEN, "now_of's longest text fits its callers' buffers");
#endif
static const char *now_of(uint64_t va, unsigned bytes, char *buf, size_t n)
{
	uint64_t v;
	if (ariel_mem_peek(va, bytes, &v))
		snprintf(buf, n, "%#" PRIx64, v);
	else if (errno == EIO)
		snprintf(buf, n, "%s", AGC_NOW_EIO);
	else
		snprintf(buf, n, "not readable: errno %d", errno);
	return buf;
}

/* a buffer that did not finish (3A; a graphics one too since C2): the waits on memory it holds, each
 * with the value at its address now, so the stop names what it was waiting for */
static void print_waits(const struct job *j)
{
	char who[48];
	if (j->queue)
		snprintf(who, sizeof who, "queue %#x buffer #%u", j->queue, j->serial);
	else
		snprintf(who, sizeof who, "graphics queue buffer #%u", j->serial);
	if (!j->memwaits) {
		printf("[agcdriver] %s: no WAIT_REG_MEM on memory in it\n", who);
		return;
	}
	for (unsigned k = 0; k < j->memwaits && k < AGC_MAX_WAITS; k++) {
		const struct agc_memwait *w = &j->wait[k];
		char now[AGC_NOW_LEN];
		printf("[agcdriver] %s: wait at dword %u on %#" PRIx64 " (now %s), function %u, reference %#"
		       PRIx64 ", mask %#" PRIx64 "\n", who, w->at, w->va, now_of(w->va, w->wide ? 8u : 4u, now, sizeof now),
		       w->func, w->ref, w->mask);
	}
	if (j->memwaits > AGC_MAX_WAITS)
		printf("[agcdriver] %s: %u more wait(s)\n", who, j->memwaits - AGC_MAX_WAITS);
}

/* a graphics buffer that did not finish (its cut not reached, its fence not signalled): every
 * tessellated draw it holds, in the walk's order, with the walk line's fields, so the stop shows
 * whether the hang may sit at one (title D's tess5, 2026-12-09: a GPU hang with tessellated draws
 * running, the walk's log lines only for the run's first 8). At most AGC_MAX_TESS; the rest counted */
/* a graphics buffer that did not finish: every jump it holds (INDIRECT_BUFFER, a chain or a call),
 * in the walk's order, where it lies and the cuts before it (struct agc_jump), so its tessellated
 * draws in jump targets (print_tess) and the cut not reached can be placed against each other
 * (title D's tess7). At most AGC_MAX_JUMPS; the rest counted */
static void print_jumps(const struct job *j)
{
	if (j->queue)
		return;
	if (!j->njumps) {
		printf("[agcdriver] graphics queue buffer #%u: no jump (INDIRECT_BUFFER) in it\n", j->serial);
		return;
	}
	printf("[agcdriver] graphics queue buffer #%u: %u jump(s) (INDIRECT_BUFFER) in it\n", j->serial, j->njumps);
	for (unsigned k = 0; k < j->njumps && k < AGC_MAX_JUMPS; k++) {
		const struct agc_jump *u = &j->jump[k];
		char in[64] = "", place[32];
		if (u->in)
			snprintf(in, sizeof in, " of the jump target %#" PRIx64, u->in);
		if (u->cut < j->ncuts)
			snprintf(place, sizeof place, "before cut %u", u->cut);
		else
			snprintf(place, sizeof place, "after the last cut");
		printf("[agcdriver] graphics queue buffer #%u: jump %u at dword %u%s: %s to %#" PRIx64 ", %u dwords; %s\n",
		       j->serial, k, u->at, in, u->chain ? "a chain" : "a call", u->target, u->size, place);
	}
	if (j->njumps > AGC_MAX_JUMPS)
		printf("[agcdriver] graphics queue buffer #%u: %u more jump(s) not kept (Ariel's bound of %u per buffer)\n",
		       j->serial, j->njumps - AGC_MAX_JUMPS, AGC_MAX_JUMPS);
}

static void print_tess(const struct job *j)
{
	if (j->queue)
		return;                 /* the compute walk lets no draw through */
	if (!j->ntess) {
		printf("[agcdriver] graphics queue buffer #%u: no tessellated draw (HS_EN) in it\n", j->serial);
		return;
	}
	if (!j->tess_list) {
#if AGC_TESS_MUTATION == 4      /* control (make check): the full table's line without the draws' count */
		printf("[agcdriver] graphics queue buffer #%u: tessellated draw(s) (HS_EN) in it, none kept (Ariel's "
		       "table of %u lists was full)\n", j->serial, TESS_LISTS);
#else
		printf("[agcdriver] graphics queue buffer #%u: %u tessellated draw(s) (HS_EN) in it, none kept (Ariel's "
		       "table of %u lists was full)\n", j->serial, j->ntess, TESS_LISTS);
#endif
		return;
	}
	printf("[agcdriver] graphics queue buffer #%u: %u tessellated draw(s) (HS_EN) in it\n", j->serial, j->ntess);
	for (unsigned k = 0; k < j->ntess && k < AGC_MAX_TESS; k++) {
		const struct agc_tess *t = &g_tess_lists[j->tess_list - 1u][k];
		char in[64] = "", f[1024], place[128];
		struct tess_read now;
		if (t->multi)
			tess_read_now(t, &now);         /* at the stop: what the GPU would read now */
		if (t->where)
			snprintf(in, sizeof in, " of the jump target %#" PRIx64, t->where);
		int len = t->cut < j->ncuts ? snprintf(place, sizeof place, "before cut %u", t->cut)
					    : snprintf(place, sizeof place, "after the last cut");
		if (t->where)
			snprintf(place + len, sizeof place - len, ", reached through the jump at dword %u of the buffer "
				 "handed over", t->top);
		printf("[agcdriver] graphics queue buffer #%u: tessellated draw %u at dword %u%s (%#x): %s; %s\n", j->serial,
		       t->n, t->at, in, t->word, tess_fields(t, t->multi ? &now : NULL, f, sizeof f), place);
	}
	if (j->ntess > AGC_MAX_TESS)
		printf("[agcdriver] graphics queue buffer #%u: %u more tessellated draw(s) not kept (Ariel's bound of %u "
		       "per buffer)\n", j->serial, j->ntess - AGC_MAX_TESS, AGC_MAX_TESS);
}

/* a compute buffer done (Concretely 5, a diagnosis for the first runs): the value now at each
 * COPY_DATA destination it holds (title C's calibration copies the GPU clock four times: expected
 * not 0 and increasing) */
static void print_copies(const struct job *j)
{
	for (unsigned k = 0; k < j->copies && k < AGC_MAX_COPIES; k++) {
		const struct agc_copy *c = &j->copy[k];
		char v[AGC_NOW_LEN];
		printf("[agcdriver] queue %#x buffer #%u: COPY_DATA at dword %u wrote %#" PRIx64 " (%u bytes): %s\n",
		       j->queue, j->serial, c->at, c->va, c->bytes, now_of(c->va, c->bytes == 8u ? 8u : 4u, v, sizeof v));
	}
	if (j->copies > AGC_MAX_COPIES)
		printf("[agcdriver] queue %#x buffer #%u: %u more COPY_DATA(s)\n", j->queue, j->serial,
		       j->copies - AGC_MAX_COPIES);
}

static bool trace_on(void)
{
	static int on = -1;
	if (on < 0) {
		const char *e = getenv("ARIEL_SUBMIT_TRACE");
		on = e && !strcmp(e, "1");
		if (on)
			printf("[agcdriver] ARIEL_SUBMIT_TRACE=1: every packet an IB of its own, traced\n");
	}
	return on;
}

/* a piece of the title's runs into ibs (one IB, or traced packet by packet: the walk let no jump
 * through under the trace, so the piece lies in the buffer handed over) */
static void add_run(const struct job *j, const struct piece *pc, struct agc_ib *ibs, unsigned *n, unsigned *ntrace)
{
	if (!pc->dw)
		return;
	if (!trace_on()) {
		ibs[(*n)++] = (struct agc_ib){ pc->va, pc->dw };
		return;
	}
	const uint32_t *p = (const uint32_t *)(uintptr_t)j->va;
	uint32_t from = (uint32_t)((pc->va - j->va) / 4u), to = from + pc->dw;
	const struct agc_gpu_ops *g = ariel_agc_gpu();
	for (uint32_t i = from; i < to;) {
		uint32_t len = p[i] == NOP_PAD ? 1u : ((p[i] >> 16) & 0x3fffu) + 2u;
		if (*n + 2 > AGC_MAX_IBS - 3)   /* the pass, the mark and the end stamp may still follow */
			job_stop(j, "the trace needs more IBs than one GFX job takes (192)", *n);
		int r = g->trace((*ntrace)++, i + 1u, false, &ibs[(*n)++]);
		if (r)
			job_stop(j, "a trace IB could not be made", r);
		ibs[(*n)++] = (struct agc_ib){ j->va + (uint64_t)i * 4u, len };
		if (p[i] != NOP_PAD && ((p[i] >> 8) & 0xffu) == OP_DISPATCH_DIRECT) {
			if (*n + 1 > AGC_MAX_IBS - 3)
				job_stop(j, "the trace needs more IBs than one GFX job takes (192)", *n);
			if ((r = g->trace((*ntrace)++, (i + 1u) | 0x80000000u, true, &ibs[(*n)++])))
				job_stop(j, "a trace IB could not be made", r);
		}
		if (j->serial == 1) {
			char line[256];
			int l = snprintf(line, sizeof line, "[agcdriver] trace: dword %3u %-22s", i,
					 p[i] == NOP_PAD ? "NOP (1 dword)" : op_name((p[i] >> 8) & 0xffu));
			for (uint32_t k = 0; k < len && k < 9; k++)
				l += snprintf(line + l, sizeof line - l, " %08x", p[i + k]);
			printf("%s%s\n", line, len > 9 ? " ..." : "");
		}
		i += len;
	}
}

/* after a timeout in trace mode: the packet the CP got to, and the three before it */
static void trace_report(const struct job *j)
{
	if (!trace_on())
		return;
	uint32_t v = ariel_agc_gpu()->trace_label();
	if (!v) {
		printf("[agcdriver] trace: the CP reached no packet of the title's\n");
		return;
	}
	const uint32_t *p = (const uint32_t *)(uintptr_t)j->va;
	if (v & 0x80000000u) {
		printf("[agcdriver] trace: the dispatch at dword %u finished; the CP stopped after it\n",
		       (v & 0x7fffffffu) - 1u);
		return;
	}
	uint32_t at = v - 1u, prev[3] = { ~0u, ~0u, ~0u };
	for (uint32_t i = 0; i < j->dw && i < at;) {
		prev[0] = prev[1], prev[1] = prev[2], prev[2] = i;
		i += p[i] == NOP_PAD ? 1u : ((p[i] >> 16) & 0x3fffu) + 2u;
	}
	printf("[agcdriver] trace: the CP's last packet reached: dword %u, %s (%#x), header %#x\n", at,
	       op_name((p[at] >> 8) & 0xffu), (p[at] >> 8) & 0xffu, p[at]);
	for (int k = 0; k < 3; k++)
		if (prev[k] != ~0u)
			printf("[agcdriver] trace:   before it: dword %u, %s (%#x), header %#x\n", prev[k],
			       op_name((p[prev[k]] >> 8) & 0xffu), (p[prev[k]] >> 8) & 0xffu, p[prev[k]]);
	uint32_t n = p[at] == NOP_PAD ? 1u : ((p[at] >> 16) & 0x3fffu) + 2u;
	char line[512];
	int len = snprintf(line, sizeof line, "[agcdriver] trace: its words:");
	for (uint32_t k = 0; k < n && k < 24 && at + k < j->dw; k++)
		len += snprintf(line + len, sizeof line - len, " %08x", p[at + k]);
	printf("%s\n", line);
}

/* where the GPU's time goes (ariel-run --run-for's summary): each buffer from its submission to its
 * fence, and each DCC decompress pass in GPU counter time (the flush before it, the pass itself) */
static pthread_mutex_t g_slock = PTHREAD_MUTEX_INITIALIZER;
static struct span { unsigned n; uint64_t sum, min, max; } g_job_span, g_dec_flush, g_dec_pass, g_gpu_title;

/* What a frame's GPU time is made of (a diagnosis, title D's menu at 40 ms a frame, 2026-11-25): each
 * graphics buffer's GPU time, its parts' start to end stamps less the spans of its rendering waits
 * held on the CPU (its gates' two stamps), kept by the buffer's place: the n-th of the title's
 * buffers since the last flip (a buffer with a flip, or a flip from the CPU; a buffer whose flip
 * lies in its middle counts whole where it ends, and its flips count as frames). The last
 * PLACE_SAMPLES of each place give its percentiles. The compute queues' buffers have no stamps: their
 * submission-to-fence wall time per queue (CPU clock: queue waits and the other queues' work
 * included, so not GPU time). Under g_slock. */
#define PLACES          24
#define PLACE_SAMPLES   1024
#define CQ_TIMED        8
static struct place {
	unsigned n, unknown;            /* buffers seen at this place; those with a stamp missing */
	uint32_t ns[PLACE_SAMPLES];     /* the last ones, ring (GPU ns, a buffer is far below 4 s) */
	uint64_t dw_sum;
} g_place[PLACES + 1];                  /* the last: every place past PLACES */
static unsigned g_place_at, g_place_frames;
static struct cq_time { uint32_t queue; unsigned n; uint32_t ns[PLACE_SAMPLES]; } g_cq_time[CQ_TIMED];

static void place_add(const struct job *j, uint64_t ns, bool known)
{
	unsigned flips = 0;
	for (unsigned k = 0; k < j->ncuts; k++)
		flips += j->cuts[k].flip;
	pthread_mutex_lock(&g_slock);
	struct place *p = &g_place[g_place_at < PLACES ? g_place_at : PLACES];
	if (known)
		p->ns[p->n++ % PLACE_SAMPLES] = ns > UINT32_MAX ? UINT32_MAX : (uint32_t)ns;
	else
		p->unknown++;
	p->dw_sum += j->dw;
	g_place_at++;
	if (flips)
		g_place_at = 0, g_place_frames += flips;
	pthread_mutex_unlock(&g_slock);
}

/* a flip from the CPU (gpu_take) closes the frame too */
static void place_cpu_flip(void)
{
	pthread_mutex_lock(&g_slock);
	g_place_at = 0, g_place_frames++;
	pthread_mutex_unlock(&g_slock);
}

static void cq_time_add(uint32_t queue, uint64_t ns)
{
	pthread_mutex_lock(&g_slock);
	for (unsigned i = 0; i < CQ_TIMED; i++)
		if (!g_cq_time[i].n || g_cq_time[i].queue == queue) {
			g_cq_time[i].queue = queue;
			g_cq_time[i].ns[g_cq_time[i].n++ % PLACE_SAMPLES] = ns > UINT32_MAX ? UINT32_MAX : (uint32_t)ns;
			break;
		}
	pthread_mutex_unlock(&g_slock);
}

/* for test_agc_submit: place i's count of timed buffers, its last GPU time (ns) and its buffers with a
 * stamp missing, and the frames closed so far */
unsigned ariel_agc_submit_place(unsigned i, uint32_t *last_ns, unsigned *unknown, unsigned *frames)
{
	pthread_mutex_lock(&g_slock);
	const struct place *p = &g_place[i < PLACES ? i : PLACES];
	unsigned n = p->n;
	*last_ns = n ? p->ns[(n - 1) % PLACE_SAMPLES] : 0;
	*unknown = p->unknown;
	*frames = g_place_frames;
	pthread_mutex_unlock(&g_slock);
	return n;
}

static int u32_cmp(const void *a, const void *b)
{
	uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
	return x < y ? -1 : x > y;
}

/* p50 and p99 (ms) of the last samples kept */
static void pct(const uint32_t *ring, unsigned n, double *p50, double *p99)
{
	static uint32_t s[PLACE_SAMPLES];
	unsigned m = n < PLACE_SAMPLES ? n : PLACE_SAMPLES;
	memcpy(s, ring, m * sizeof *s);
	qsort(s, m, sizeof *s, u32_cmp);
	*p50 = m ? s[m / 2] / 1e6 : 0;
	*p99 = m ? s[(m * 99) / 100 < m ? (m * 99) / 100 : m - 1] / 1e6 : 0;
}
static unsigned g_dec_missing, g_gpu_unknown;

static void span_add(struct span *s, uint64_t ns)
{
	if (!s->n || ns < s->min)
		s->min = ns;
	if (ns > s->max)
		s->max = ns;
	s->sum += ns;
	s->n++;
}

/* GPU time per frame (sdk/PROPOSAL-gpu-frame-time.md 1A, 2A, 3A; agc_private.h struct agc_split):
 * the worker's split, carried from one buffer to the next, and the frames it closed. g_split_mu:
 * the worker and a title thread's CPU flip (gpu_take) share `done`; the worker never calls into
 * videoout while it holds it (videoout calls gpu_take with its own lock held) */
static pthread_mutex_t g_split_mu = PTHREAD_MUTEX_INITIALIZER;
static struct agc_split g_split = { .known = true, .done_known = true };
static struct agc_gpu_frame g_gpu_frames[AGC_GPU_FRAMES];
static uint64_t g_gpu_frames_n;

void ariel_agc_split_init(struct agc_split *s)
{
	*s = (struct agc_split){ .known = true, .done_known = true };
}

void ariel_agc_split_start(struct agc_split *s, uint64_t start_ns)
{
	if (!start_ns || start_ns < s->cursor)          /* missing, or before the previous buffer's end */
		s->known = false;
	s->cursor = start_ns;                           /* the gap since the previous buffer: not counted */
	s->on = true;
}

/* one busy segment, from the cursor to a stamp the GPU wrote after it */
static void split_seg(struct agc_split *s, uint64_t t)
{
	if (!t || !s->cursor || t < s->cursor)
		s->known = false;
	else
		s->busy_ns += t - s->cursor;
	s->cursor = t;
}

void ariel_agc_split_gate(struct agc_split *s, uint64_t before_ns, uint64_t after_ns)
{
	if (s->wall)                                    /* the control: the wait counts as busy time */
		return;
	split_seg(s, before_ns);                        /* the work before the gate, done */
	if (!after_ns) {
		s->known = false;
		s->cursor = 0;
	} else if (s->cursor && after_ns > s->cursor) {
		s->cursor = after_ns;                   /* the pipe stood empty until the CP passed the gate */
	}
}

bool ariel_agc_split_mark(struct agc_split *s, uint64_t mark_ns, bool flip, uint64_t extra_ns, bool extra_known,
			  struct agc_gpu_frame *out)
{
	split_seg(s, mark_ns);
	if (!flip)
		return false;
	const uint64_t busy = s->done_ns + s->busy_ns;  /* the finished buffers since the last flip, then this one's */
	bool known = s->done_known && s->known && extra_known && extra_ns <= busy;
	*out = (struct agc_gpu_frame){ known ? busy - extra_ns : 0, extra_known ? extra_ns : 0, known };
	s->busy_ns = 0;
	s->extra_ns = 0;
	s->done_ns = 0;
	s->done_known = true;
	s->known = s->cursor != 0;                      /* the next frame starts at this mark */
	return true;
}

void ariel_agc_split_end(struct agc_split *s, uint64_t end_ns)
{
	split_seg(s, end_ns);
	if (s->nofold)                                  /* the control: the finished buffer kept open */
		return;
	s->done_ns += s->busy_ns;                       /* its fence reached: a CPU flip may take it */
	s->done_known = s->done_known && s->known;
	s->busy_ns = 0;
	s->known = true;                                /* the next buffer's start says whether it is anchored */
}

bool ariel_agc_split_cpu_flip(struct agc_split *s, struct agc_gpu_frame *out)
{
	if (!s->on)
		return false;
	*out = (struct agc_gpu_frame){ s->done_known ? s->done_ns : 0, 0, s->done_known };
	s->done_ns = 0;
	s->done_known = true;
	return true;
}

void ariel_agc_gpu_frame_flip(const struct agc_gpu_frame *f, uint32_t *gpu_ns, uint32_t *extra_ns, uint32_t *flags)
{
	*gpu_ns = f->known ? (f->title_ns > UINT32_MAX ? UINT32_MAX : (uint32_t)f->title_ns) : 0u;
	*extra_ns = f->known ? (f->extra_ns > UINT32_MAX ? UINT32_MAX : (uint32_t)f->extra_ns) : 0u;
	*flags = f->known ? ARIEL_FR_GPU : 0u;
}

static void gpu_frame_closed(const struct agc_gpu_frame *f)
{
	pthread_mutex_lock(&g_slock);
	g_gpu_frames[g_gpu_frames_n++ % AGC_GPU_FRAMES] = *f;
	if (f->known)
		span_add(&g_gpu_title, f->title_ns);
	else
		g_gpu_unknown++;
	pthread_mutex_unlock(&g_slock);
}

/* videoout's source for a flip the title makes from the CPU (3A): 1 known, 0 unknown, -1 no stamps */
static int gpu_take(uint32_t *gpu_ns, uint32_t *extra_ns)
{
	struct agc_gpu_frame f;
	pthread_mutex_lock(&g_split_mu);
	bool on = ariel_agc_split_cpu_flip(&g_split, &f);
	pthread_mutex_unlock(&g_split_mu);
	place_cpu_flip();
	if (!on)
		return -1;
	gpu_frame_closed(&f);
	uint32_t flags;
	ariel_agc_gpu_frame_flip(&f, gpu_ns, extra_ns, &flags);
	return flags != 0;
}

unsigned ariel_agc_submit_gpu_frames(struct agc_gpu_frame *out, unsigned max)
{
	pthread_mutex_lock(&g_slock);
	uint64_t have = g_gpu_frames_n < AGC_GPU_FRAMES ? g_gpu_frames_n : AGC_GPU_FRAMES;
	unsigned n = have < max ? (unsigned)have : max;
	for (unsigned i = 0; i < n; i++)
		out[i] = g_gpu_frames[(g_gpu_frames_n - n + i) % AGC_GPU_FRAMES];
	pthread_mutex_unlock(&g_slock);
	return n;
}

/*
 * The system's GPU slot of cut k in the part whose first cut is k0 (agc_private.h AGC_SMALL_CUTS): its
 * place in the part, so a buffer of several parts uses slots 0.. again in each one.
 */
static unsigned slot_at(unsigned k0, unsigned k)
{
#if AGC_SLOT_MUTATION == 1              /* control (make check, test_agc_submit_m40): the buffer's cut number */
	(void)k0;
	return k;
#else
	return k - k0;
#endif
}

/* the stamps the GPU has written up to cut `upto` (exclusive) and not yet taken: the buffer's start,
 * then each gate before it (its two stamps are written before any later mark's label: the
 * releases retire in order and the top-of-pipe copy is confirmed before the CP goes on) */
static void gpu_catch_up(const struct job *j, unsigned k0, const struct agc_gpu_ops *g, bool *started,
			 unsigned *next, unsigned upto)
{
	if (!*started) {
		ariel_agc_split_start(&g_split, g->stamp(AGC_STAMP_START));
		*started = true;
	}
	for (; *next < upto; (*next)++)
		if (j->cuts[*next].wait)
			ariel_agc_split_gate(&g_split, g->stamp(AGC_STAMP_GATE_BEFORE(slot_at(k0, *next))),
					     g->stamp(AGC_STAMP_GATE_AFTER(slot_at(k0, *next))));
}

static void span_print(const char *what, const struct span *s)
{
	printf("[run] %s: %u, %.1f us on average (%.1f to %.1f)\n", what, s->n, s->n ? s->sum / 1e3 / s->n : 0.0,
	       s->min / 1e3, s->max / 1e3);
}

void ariel_agc_submit_report_time(void)
{
	pthread_mutex_lock(&g_slock);
	span_print("GPU: the title's buffers from submission to fence (wall clock, rendering waits included)",
		   &g_job_span);
	span_print("GPU: the DCC decompress pass itself (draw, flush, key fill; GPU counter)", &g_dec_pass);
	span_print("GPU: the flush before each pass (the title's work still in the pipe; GPU counter)", &g_dec_flush);
	if (g_dec_missing)
		printf("[run] GPU: %u pass(es) with a counter value missing\n", g_dec_missing);
	span_print("GPU: the title's work per frame (busy time between flips, the pass apart; GPU counter)",
		   &g_gpu_title);
	if (g_gpu_unknown)
		printf("[run] GPU: %u frame(s) with a stamp missing (time unknown)\n", g_gpu_unknown);
	if (g_place_frames) {
		printf("[run] GPU time per graphics buffer by its place after the last flip (start to end stamp, waits "
		       "held on the CPU taken out; GPU counter; %u flip(s); the last %u of each place):\n", g_place_frames,
		       PLACE_SAMPLES);
		double sum = 0;
		for (unsigned i = 0; i <= PLACES; i++) {
			const struct place *p = &g_place[i];
			if (!p->n && !p->unknown)
				continue;
			double p50, p99;
			pct(p->ns, p->n, &p50, &p99);
			sum += p50;
			printf("[run]   %s%2u: %u buffer(s), p50 %.3f ms, p99 %.3f, %llu dwords on average, %u stamp(s) "
			       "missing\n", i == PLACES ? ">=" : "#", i + 1, p->n, p50, p99,
			       (unsigned long long)(p->dw_sum / (p->n + p->unknown)), p->unknown);
		}
		printf("[run]   the places' p50s add up to %.3f ms\n", sum);
	}
	for (unsigned i = 0; i < CQ_TIMED && g_cq_time[i].n; i++) {
		double p50, p99;
		pct(g_cq_time[i].ns, g_cq_time[i].n, &p50, &p99);
		printf("[run] compute queue %#x: %u submission(s) (a buffer cut by a wait on the CPU is two), to fence p50 %.3f ms, p99 %.3f (wall clock: "
		       "not GPU time)\n", g_cq_time[i].queue, g_cq_time[i].n, p50, p99);
	}
	pthread_mutex_unlock(&g_slock);
}

/* ------------------------------------------------------------ The waits carried on the CPU
 *
 * sdk/PROPOSAL-compute-queue/amendment-2.md, amendment 2 (approved 2026-11-24): W-A, W2-a, W3, W4-a.
 *
 * Why. A title's buffer may open with a WAIT_REG_MEM on a label another queue's buffer releases, and
 * that buffer may be handed over later (title D's engine: each queue's fence labels,
 * research/libSceAgcDriver-spec/batch-3-and-lot-4.md "A wait across queues"). The console's CP holds the queue at the
 * packet without a limit known to us. Under amdgpu a job at a wait is, to the kernel, a hang: the
 * scheduler's timeout (10000 ms for every ring, linux v6.18.62 amdgpu_device.c:4370) resets the
 * ring (amdgpu_job.c:88-185; run `ao2q`, 2026-11-23), and nothing takes a job off a ring before.
 *
 * What is done (W-A). The walk cuts the buffer at a wait on memory in its opening (W2-a,
 * keeps_opening above): the packet does not go to the GPU, the pieces before it are one kernel job,
 * submitted first, with its preamble, marks and 2 s limits as any job; the queue's worker then
 * polls the label on the CPU at its 50 us step until (value & mask) <function> reference holds (the
 * 32-bit form reads 4 bytes, the 64-bit form 8; the poll-interval dword is not used) and goes on with
 * what follows, the next job. A wait that opens the buffer makes no job before it. The worker does
 * not wait for the job before the wait to finish before it looks at the label (the CP does not wait
 * for the pipeline); it takes that job's fence while it polls, and submits the next job after both.
 * A buffer at a wait is on no ring: the kernel has nothing to time out and a stop leaves nothing.
 * Which waits: the memory space (mem_space 1), not predicated, functions 0-6; function 7 (it never
 * ends, on the CPU or the GPU) and operation bits not 0 (wait_operation_stop) stop by name wherever
 * the wait is. Each part is a job of its own
 * for the GPU time per frame too: its stamps open and close the split as a buffer's do, so a frame's
 * GPU time is its parts' and the hold between them is not counted. A wait on a register, a predicated one or one after
 * the opening stays on the GPU as before (in its job, under the 2 s stop), each kind counted and
 * logged once per run.
 *
 * The limit (W4-a): none, as on the console, and not silent: a line when a hold passes 2 s and one
 * every 10 s after; the held buffers and every queue's state in the run's summary and at any stop
 * (ariel_agc_submit_report_queues). While a queue's worker holds a buffer at such a wait, with
 * nothing of the buffer left on the GPU, the run's summary names it. A change of the title's memory
 * does not wait for any queue (sdk/PROPOSAL-vm-unmap-sync/proposal.md Amendment 1, A1); an unmap of a
 * label such a wait still reads stops by name (ariel_agc_submit_names, B1). A queue still takes 8
 * buffers; a title thread blocked handing over a ninth is counted in the report.
 *
 * The compare functions: AnyPS5 6c1efc7 Execution/src/Pm4.cpp:599-613 (0 always, 1 <, 2 <=, 3 ==,
 * 4 !=, 5 >=, 6 >, 7 never) on (value & mask) against the reference; mesa
 * packets/cp_pm4_table_data_gfx11.json WAIT_REG_MEM enum function (always_pass, less_than_ref_value,
 * less_than_equal_to_the_ref_value, equal_to_the_reference_value, not_equal_reference_value,
 * greater_than_or_equal_reference_value, greater_than_reference_value, reserved7).
 */
#define POLL_NS         50000ull
/* the first line of a hold (W4-a, 2 s) and the interval of the next ones (10 s); the tests shorten them */
static uint64_t g_hold_say_ns = 2000000000ull, g_hold_again_ns = 10000000000ull;

void ariel_agc_submit_hold_lines(uint64_t first_ns, uint64_t again_ns)
{
	g_hold_say_ns = first_ns;
	g_hold_again_ns = again_ns;
}

static unsigned g_holds;                        /* holds so far (the wait did not hold when first read) */
static unsigned g_wbs, g_wb_holds, g_wb_failed; /* write-back jobs handed over; holds that ended after one;
						 * hand-overs or fence reads that failed */
static uint64_t g_wb_give_max, g_wb_look_max;   /* the longest write-back hand-over (agc_gpu_ops wb: the
						 * CS ioctl on the board) and fence look (wb_done) in the run, ns */
static int g_wb_vm;                             /* where write-backs go (amendment 4): 0 none handed over
						 * yet, 1 the system's own VM, < 0 the held queues' own
						 * contexts (wb_vm's answer: the system's VM not made) */
static unsigned g_cpu_waits_run;                /* waits cut by the walk, every buffer handed over */
static unsigned g_gpu_waits_run[GW_KINDS];      /* waits left on the GPU, by kind */

static bool wait_holds(const struct agc_memwait *w, uint64_t v)
{
	v &= w->mask;
	switch (w->func) {
	case 0: return true;
	case 1: return v < w->ref;
	case 2: return v <= w->ref;
	case 3: return v == w->ref;
	case 4: return v != w->ref;
	case 5: return v >= w->ref;
	case 6: return v > w->ref;
	}
	return false;
}

static uint64_t wait_now(const struct agc_memwait *w)
{
	return w->wide ? *(const volatile uint64_t *)(uintptr_t)w->va : *(const volatile uint32_t *)(uintptr_t)w->va;
}

static const char *queue_name(uint32_t queue, char *buf, size_t n)
{
	if (queue)
		snprintf(buf, n, "queue %#x", queue);
	else
		snprintf(buf, n, "graphics queue");
	return buf;
}

/* a job's fence wait answered an error: the stop, a graphics buffer's tessellated draws first */
static void fence_failed(const struct job *j, int r)
{
	print_jumps(j);
#if AGC_TESS_MUTATION != 2      /* control (make check): this stop without the list, as before */
	print_tess(j);
#endif
	job_stop(j, "the fence wait failed", r);
}

/* a job's fence not signalled in 2 s: the stop, naming the buffer's waits on the GPU */
static void fence_stop(const struct job *j, int r)
{
	if (j->queue)
		printf("[agcdriver] queue %#x buffer #%u: the fence did not signal in 2 s\n", j->queue, j->serial);
	print_waits(j);
	print_jumps(j);
	print_tess(j);
	if (!j->queue)
		trace_report(j);
	ariel_agc_stop_dump(j->queue, j->serial, "its fence did not signal in 2 s");  /* before the teardown */
	job_stop(j, "the submission's fence did not signal in 2 s (its waits above); look at the kernel's messages", r);
}

static int fence_step(const struct job *j, uint64_t seq, uint64_t ns)
{
	const struct agc_gpu_ops *g = ariel_agc_gpu();
	return j->queue ? g->cq_wait(j->queue, seq, ns) : g->wait(seq, ns);
}

/*
 * The GL2 write-back (sdk/PROPOSAL-compute-queue/amendment-3.md, approved 2026-12-07).
 *
 * Why. A title's memory is mapped MTYPE NC (no MTYPE flag: Linux v6.18 gmc_v10_0.c:503-507), which
 * the GPU's GL2 caches. A write another queue makes through the GL2 (title F's graphics buffer #186:
 * WRITE_DATA dst_sel TC_L2, policy LRU) stays there, unseen by the CPU, until a GL2 write-back; the
 * kernel's fence after every job writes it back (gfx_v10_0.c gfx_v10_0_ring_emit_fence), but a job
 * that then waits on the GPU for what the held queue would do never reaches it: a deadlock the
 * console does not have (its CP reads the label through the same GL2). Board, 20 iterations each
 * (research/label-visibility-to-the-cpu.md, "Results"): such a write was not seen by the CPU in
 * 200 ms (20 of 20) while its job waited; a compute job handed over meanwhile made it visible 0.11
 * to 0.29 ms after its hand-over (20 of 20, with or without an ACQUIRE_MEM GL2_WB of its own).
 *
 * What is done. While the queue is held (nothing of the buffer on the GPU, the wait does not hold),
 * its worker hands over a write-back job on its own queue (agc_gpu_ops wb: ACQUIRE_MEM GL2_WB |
 * GLM_WB | GLM_INV), at the first miss and then every WB_PERIOD_NS while it still misses, at most
 * one outstanding: no other until the last one's fence is seen signaled (wb_done, not blocking).
 * WB_PERIOD_NS, 1 ms: the board's visibility after a hand-over was 0.11-0.29 ms, so a write-back
 * has done its work well before the next one is due; a write made after a write-back waits for the
 * next one, so the period bounds the added latency (about 1.3 ms past the write at most, three
 * orders under the 2 s limit of a job that waits on the GPU for the held queue); the cost is one
 * small submission per ms only while a hold misses (amendment 3, "Cost"). A failed hand-over or
 * fence read is reported (the first per hold) and polling goes on, the period unchanged; the 2 s
 * limits and W4-a are unchanged.
 *
 * From which VM (sdk/PROPOSAL-compute-queue/amendment-4.md, G4-A, approved 2026-12-08). Run screen2
 * stopped with a hold whose write-back, handed over on the title's VM, never finished (inferred:
 * held by the kernel's scheduler behind a dependency of that VM). Every write-back now goes from
 * the system's own VM (agc_gpu_ops wb_vm, wb and wb_done with AGC_WB_SYSTEM_VM; agc_submit_gpu.c
 * "The system's own VM"), which holds none of the title's BOs; the board showed that path in
 * 0.115-0.169 ms (labelvis l2vm, l2vmblk, 20 of 20 each). If that VM cannot be made, the write-backs
 * go on the held queue's own context as amendment 3 built them, named once (wb_target); never none.
 */
#define WB_PERIOD_NS    1000000ull

/* where queue's next write-back goes: AGC_WB_SYSTEM_VM once wb_vm made it, else the held queue */
static uint32_t wb_target(uint32_t queue)
{
	const struct agc_gpu_ops *g = ariel_agc_gpu();
#if AGC_WB_MUTATION == 2        /* control (make check, test_agc_submit_m8): amendment 3's path, the held queue */
	return queue;
#endif
	if (!g->wb_vm)
		return queue;
	int r = g->wb_vm();
	if (!r) {
		__atomic_store_n(&g_wb_vm, 1, __ATOMIC_RELAXED);
		return AGC_WB_SYSTEM_VM;
	}
	int was = 0;
	if (__atomic_compare_exchange_n(&g_wb_vm, &was, r < 0 ? r : -1, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED))
		printf("[waits] the GL2 write-back's own VM could not be made (%d): write-backs go on the held queue's own "
		       "context (amendment 3), where a dependency of the title's VM can hold them (amendment 4)\n", r);
	return queue;
}

/* the VM of the run's write-backs, for the lines below */
static const char *wb_vm_name(void)
{
	int v = __atomic_load_n(&g_wb_vm, __ATOMIC_RELAXED);
	return v > 0 ? "from the system's own VM (amendment 4)" : v < 0 ? "on the held queues' own contexts (the "
	       "system's VM could not be made)" : "none handed over yet";
}

static void max_ns(uint64_t *m, uint64_t v)
{
	uint64_t o = __atomic_load_n(m, __ATOMIC_RELAXED);
	while (v > o && !__atomic_compare_exchange_n(m, &o, v, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED))
		;
}

static void wb_step(struct subq *sq, const struct job *j, uint64_t t, uint64_t *next, bool *told)
{
	const struct agc_gpu_ops *g = ariel_agc_gpu();
	char who[32];
	if (!g->wb || !g->wb_done)
		return;
	if (sq->wb_out) {               /* at most one outstanding */
		uint64_t t1 = now_ns();
		int r = g->wb_done(sq->wb_q, sq->wb_seq);
		max_ns(&g_wb_look_max, now_ns() - t1);
		if (r == 1)
			return;
		__atomic_store_n(&sq->wb_out, false, __ATOMIC_RELEASE);
		if (sq->wb_prev)        /* an earlier hold's: counted in that hold's hand-overs, not seen here */
			__atomic_store_n(&sq->wb_prev, false, __ATOMIC_RELAXED);
		else if (!r)
			__atomic_add_fetch(&sq->wb_seen, 1u, __ATOMIC_RELAXED);
		if (r < 0) {
			__atomic_add_fetch(&g_wb_failed, 1u, __ATOMIC_RELAXED);
			if (!*told)
				printf("[waits] %s buffer #%u: the GL2 write-back job's fence could not be read (%d); the "
				       "wait is polled on\n", queue_name(j->queue, who, sizeof who), j->serial, r);
			*told = true;
		}
	}
#if AGC_WB_MUTATION == 1                /* control (make check, test_agc_submit_m7): no write-back */
	return;
#endif
	if (t < *next)
		return;
	*next = t + WB_PERIOD_NS;
	/* fix B: nothing more to the kernel once the exit waits for it; marked first, as final_gate */
	__atomic_store_n(&sq->wb_giving, 1u, __ATOMIC_SEQ_CST);
	if (__atomic_load_n(&g_final, __ATOMIC_SEQ_CST)) {
		__atomic_store_n(&sq->wb_giving, 0u, __ATOMIC_RELEASE);
		return;
	}
	uint64_t seq = 0, t1 = now_ns();
	const uint32_t to = wb_target(j->queue);
	int r = g->wb(to, &seq);
	uint64_t t2 = now_ns();
	max_ns(&g_wb_give_max, t2 - t1);
	if (r) {
		__atomic_store_n(&sq->wb_giving, 0u, __ATOMIC_RELEASE);
		__atomic_add_fetch(&g_wb_failed, 1u, __ATOMIC_RELAXED);
		if (!*told)
			printf("[waits] %s buffer #%u: the GL2 write-back job was refused (%d); the wait is polled on, "
			       "the next one in %.0f ms\n", queue_name(j->queue, who, sizeof who), j->serial, r,
			       WB_PERIOD_NS / 1e6);
		*told = true;
		return;
	}
	/* the fence's sequence, time and hold first, then wb_out with release (wb_state) */
	__atomic_store_n(&sq->wb_seq, seq, __ATOMIC_RELAXED);
	__atomic_store_n(&sq->wb_q, to, __ATOMIC_RELAXED);
	__atomic_store_n(&sq->wb_t, t2, __ATOMIC_RELAXED);
	__atomic_store_n(&sq->wb_prev, false, __ATOMIC_RELAXED);
	__atomic_store_n(&sq->wb_out, true, __ATOMIC_RELEASE);
	__atomic_store_n(&sq->wb_giving, 0u, __ATOMIC_RELEASE);
	__atomic_add_fetch(&sq->wb_n, 1u, __ATOMIC_RELAXED);
	__atomic_add_fetch(&g_wbs, 1u, __ATOMIC_RELAXED);
}

/*
 * The write-back's state for the held line and the queues' report (amendment 3, "Run screen2"): in
 * this hold, how many were handed over and how many of those seen signaled; the one outstanding,
 * its fence's sequence, its age since its hand-over returned and whether an earlier hold handed it
 * over (a fence that never signals stops the write-backs: one outstanding, which the next hold
 * starts with); the longest hand-over and fence look in the run. Empty when the GPU has no
 * write-back.
 *
 * Read from the queue's worker (the held line) and from other threads (the queues' report): wb_out
 * is loaded with acquire, so the sequence, time and hold of the write-back that set it are seen;
 * best-effort past that: a report taken while the worker hands over the next one may pair the flag
 * with that next one's values, and the two counts may straddle a new hold's reset (so the seen
 * count is capped at the handed-over one, never printed above it). Each value is read whole.
 */
static void wb_state(const struct subq *sq, uint64_t t, char *buf, size_t n)
{
	const struct agc_gpu_ops *g = ariel_agc_gpu();
	buf[0] = 0;
	if (!g->wb || !g->wb_done)
		return;
	const bool out = __atomic_load_n(&sq->wb_out, __ATOMIC_ACQUIRE);
	const bool prev = __atomic_load_n(&sq->wb_prev, __ATOMIC_RELAXED);
	const uint64_t seq = __atomic_load_n(&sq->wb_seq, __ATOMIC_RELAXED), wt = __atomic_load_n(&sq->wb_t, __ATOMIC_RELAXED);
	unsigned seen = __atomic_load_n(&sq->wb_seen, __ATOMIC_RELAXED);
	const unsigned given = __atomic_load_n(&sq->wb_n, __ATOMIC_RELAXED);
	if (seen > given)
		seen = given;
	int l = snprintf(buf, n, "; GL2 write-backs in this hold (amendment 3): %u handed over, %u seen done, ",
			 given, seen);
	if (l < 0 || (size_t)l >= n)
		return;
	if (out)
		l += snprintf(buf + l, n - (size_t)l, "fence %" PRIu64 "%s outstanding for %.1f ms", seq,
			      prev ? " (handed over in an earlier hold)" : "", t > wt ? (t - wt) / 1e6 : 0.0);
	else
		l += snprintf(buf + l, n - (size_t)l, "none outstanding");
	if (l < 0 || (size_t)l >= n)
		return;
	snprintf(buf + l, n - (size_t)l, "; the longest hand-over in the run %.3f ms, fence look %.3f ms; write-backs %s",
		 __atomic_load_n(&g_wb_give_max, __ATOMIC_RELAXED) / 1e6,
		 __atomic_load_n(&g_wb_look_max, __ATOMIC_RELAXED) / 1e6, wb_vm_name());
}

/*
 * Cut k of buffer j, a wait carried on the CPU (W-A): returns once it holds. *pending: the job
 * before it (fence seq, its last cut reached at `last`) not yet known finished; its fence is taken
 * here at the poll's step, under the 2 s limit from `last`. The queue counts as held (for the
 * reports; the idle wait it was left out of was removed on 2026-12-07, PROPOSAL-vm-unmap-sync
 * Amendment 1) only while nothing of the buffer is on the GPU and the wait does not hold.
 */
static void hold_poll(struct subq *sq, const struct job *j, unsigned k, uint64_t seq, bool *pending, uint64_t last)
{
	const struct agc_memwait *w = &j->cuts[k].mw;
	const uint64_t t0 = now_ns();
	uint64_t say = t0 + g_hold_say_ns, v, wb_next = 0;
	bool held = false, said = false, wb_told = false;
	char who[32], wbs_said[384];
	for (;;) {
		v = wait_now(w);
		if (wait_holds(w, v))
			break;
		if (*pending) {
			int r = fence_step(j, seq, POLL_NS);
#if AGC_HELD_MUTATION == 4      /* control (test_agc_submit_m63): a part still running taken as finished */
			r = r == 1 ? 0 : r;
#endif
			if (!r) {
				*pending = false;
				__atomic_store_n(&sq->seq_seen, seq, __ATOMIC_RELEASE);
			}
			else if (r != 1)
				fence_failed(j, r);
			else if (now_ns() - last > CUT_TIMEOUT_NS)
				fence_stop(j, r);
			continue;
		}
		if (!held) {
			pthread_mutex_lock(&g_qlock);
			sq->held = true;
			sq->hold = *w;
			sq->hold_t0 = t0;
			__atomic_store_n(&sq->wb_n, 0u, __ATOMIC_RELAXED);
			__atomic_store_n(&sq->wb_seen, 0u, __ATOMIC_RELAXED);
			/* one still outstanding was handed over in an earlier hold: named so, in neither count */
			__atomic_store_n(&sq->wb_prev, sq->wb_out, __ATOMIC_RELAXED);
			pthread_mutex_unlock(&g_qlock);
			held = true;
			__atomic_add_fetch(&g_holds, 1u, __ATOMIC_RELAXED);
		}
		uint64_t t = now_ns();
		wb_step(sq, j, t, &wb_next, &wb_told);
		if (t >= say) {
			wb_state(sq, t, wbs_said, sizeof wbs_said);
			printf("[waits] %s buffer #%u held %.0f s at its wait at dword %u on %#" PRIx64 " (function %u, "
			       "reference %#" PRIx64 ", mask %#" PRIx64 "): it reads %#" PRIx64 "; carried on the CPU, no "
			       "limit (amendment 2, W4-a), nothing of the buffer on the GPU%s\n",
			       queue_name(j->queue, who, sizeof who), j->serial, (t - t0) / 1e9, w->at, w->va, w->func,
			       w->ref, w->mask, v, wbs_said);
			say += g_hold_again_ns;
			said = true;
		}
		struct timespec ts = { 0, (long)POLL_NS };
		nanosleep(&ts, NULL);
	}
	/* the label is not read again: its cut is past for ariel_agc_submit_names (an unmap of the label
	 * may come now); taken for every wait, held or not */
	pthread_mutex_lock(&g_qlock);
	sq->held = false;
	sq->next_hold = k + 1;
	pthread_mutex_unlock(&g_qlock);
	if (said || (held && j->serial <= LOGGED))
		printf("[waits] %s buffer #%u: its wait at dword %u held after %.3f s (the label reads %#" PRIx64 ")\n",
		       queue_name(j->queue, who, sizeof who), j->serial, w->at, (now_ns() - t0) / 1e9, v);
	if (held && sq->wb_n) {
		__atomic_add_fetch(&g_wb_holds, 1u, __ATOMIC_RELAXED);
		if (sq->wb_said != j->serial)   /* once per buffer */
			printf("[waits] %s buffer #%u: its wait at dword %u held after %.3f s and %u GL2 write-back job(s) "
			       "(amendment 3; %s; the label reads %#" PRIx64 ")\n", queue_name(j->queue, who, sizeof who),
			       j->serial, w->at, (now_ns() - t0) / 1e9, sq->wb_n, wb_vm_name(), v);
		sq->wb_said = j->serial;
	}
}

/*
 * The parts of buffer j, one submission each: its pieces [p0, p1), its cuts on the GPU [k0, k1). A
 * part ends at the next wait carried on the CPU (W-A; its cut's index in hold, else -1), or, on a
 * compute queue, where one more run would pass the kernel's IB limit ("A job past the kernel's IB
 * limit" below): the next part is then `resumed`. With j->save each run from piece j->save_from on takes one
 * IB more (its save).
 * empty: it has no run and no cut.
 */
struct part {
	unsigned p0, p1, k0, k1;
	int hold;
	bool empty, last, resumed;
};

static bool next_part(const struct job *j, struct part *t)
{
	if (t->last)
		return false;
	t->resumed = t->p1 && t->hold < 0;
	t->p0 = t->p1;
	t->k0 = t->hold < 0 ? t->k1 : (unsigned)t->hold + 1u;
	t->k1 = t->k0;
	t->hold = -1;
	t->empty = true;
	unsigned n = t->resumed ? 2u : 1u;      /* a compute job's IBs: the preamble, the registers' IB */
	for (; t->p1 < j->npieces && t->hold < 0; t->p1++) {
		const struct piece *pc = &j->pieces[t->p1];
		const bool held = pc->cut >= 0 && j->cuts[pc->cut].hold, mark = pc->cut >= 0 && !held;
		n += (pc->dw != 0) * (1u + (j->save && t->p1 >= j->save_from)) + mark;
		if (j->queue && n > AGC_MAX_CQ_IBS)
			return true;
		t->hold = held ? pc->cut : -1;
		t->k1 += mark;
		t->empty = t->empty && !pc->dw && !mark;
	}
	t->last = t->hold < 0;
	return true;
}

static const char *start_reg(uint64_t at, uint64_t len);
static uint32_t packet_dwords(const uint32_t *w, uint32_t left);

/* whether run pc holds a COND_EXEC (EXEC_COUNT, dword 4 [13:0]) whose range goes past the run's end */
static bool cond_exec_past(const struct piece *pc)
{
	const uint32_t *b = (const uint32_t *)(uintptr_t)pc->va;
	for (uint32_t i = 0, n; i < pc->dw && (n = packet_dwords(b + i, pc->dw - i)); i += n)
		if (n == 5u && ((b[i] >> 8) & 0xffu) == OP_COND_EXEC && (b[i + 4] & 0x3fffu) > pc->dw - i - n)
			return true;
	return false;
}

/* the slot of cut k in part t (slot_at) */
static unsigned slot_of(const struct part *t, unsigned k)
{
	return slot_at(t->k0, k);
}

/*
 * The value a part's marks and gates write and its worker waits for: one per part of the queue
 * (never 0, which a label holds before its first write), so a slot that an earlier part of the
 * same buffer used (its label holding that part's value) is not read as reached. The worker alone
 * writes mark_value.
 */
static uint32_t part_value(struct subq *sq, const struct job *j)
{
#if AGC_SLOT_MUTATION == 2              /* control (make check, test_agc_submit_m41): the buffer's serial */
	(void)sq;
	return j->serial;
#else
	(void)j;
	if (!++sq->mark_value)
		++sq->mark_value;
	return sq->mark_value;
#endif
}

/* ARIEL_SUBMIT_TRACE=1 (a diagnosis): stops the buffer before its job would need more IBs than the
 * kernel takes in one (192, AGC_MAX_IBS): the trace's IBs are not called */
static void trace_room(const struct job *j, unsigned n, unsigned more)
{
	if (trace_on() && n + more > AGC_MAX_IBS)
		job_stop(j, "the trace needs more IBs than one GFX job takes (192)", n);
}

/*
 * A job past the kernel's IB limit (2026-12-26; title I has 48 interrupt-release sites, so the number
 * of cuts has no small bound).
 *
 * Why a cut needs an IB of the system's. On the console the CP raises the release's interrupt and the
 * driver delivers it (agc_driver.c). Under amdgpu a user IB's interrupt reaches the kernel's fence
 * handling only (Linux gfx_v10_0.c gfx_v10_0_eop_irq: amdgpu_fence_process), never the process: the
 * worker learns the point from a label an end-of-pipe release of the system's writes right after it.
 *
 * The limits. The kernel takes at most 192 IBs in a GFX job and 125 in a compute job (v6.18
 * amdgpu_ring.c:57-70 amdgpu_ring_max_ibs, checked at amdgpu_cs.c:118) and sizes the ring for them.
 * A cut costs two (the run, its mark), so about 94 and 61 cuts. Below them nothing changes: one job
 * of the IBs as they lie.
 *
 * Graphics: still one job. Two would lose the title's register state (each job starts with the
 * system's CLEAR_STATE and preamble, and another process may run between them), and what the CP holds
 * cannot all be written back (predication, the CLEAR_STATE stack). So one IB of the system's calls the
 * runs, marks, gates and passes in the same order: an INDIRECT_BUFFER without CHAIN runs another IB,
 * then goes on with the next packet of this one. RADV runs secondary command buffers so on the GFX
 * ring from GFX8 on, indirect draws included (mesa 26.2.6 radv_amdgpu_cs.c:662-702,
 * radv_cmd_buffer.c:10204-10207; the words: ac_cmdbuf_cp.c:17-34). It is also how the console runs one
 * buffer from another (sceAgcDcbJump, mode 0). The title's own jumps were followed by the walk, so no
 * call nests in these. Measured on gfx1013 with unpadded runs (tests/plans/system-cuts.tests, 7 of 7
 * on 2026-12-26): releases, dispatches, and draws with context state another called run set.
 *
 * What a called run may hold: only the packets shown to work there (shown_in_called_ib, each with its
 * evidence). Any other and a DCC decompress pass stop by name
 * (not_in_called_ib) until a board test shows them.
 *
 * Compute: these calls "are not supported on compute queues" (radv_cmd_buffer.c:10254). The buffer
 * goes on in a further job of the same queue, after the fence of the one before (next_part). The state
 * a compute buffer can hold is small: the walk (not_on_compute) lets it set SH registers and the
 * indirect base only. The job starts with them after the system's preamble (cq_registers). The
 * thread-trace tag around a wait (uconfig 0x342) is not written again: it marks a trace, no work
 * reads it.
 *
 * Their values are the ones the GPU read in the jobs before. The CPU cannot read them from the
 * title's memory: after the job, an interrupt of it has told the title the memory is free; before it,
 * an earlier packet, a dispatch or another queue may still write a register array or a packet. No
 * packet is known to save the SH registers (Mesa's COPY_DATA from a register reads counters, never
 * these). So the GPU copies what it is about to read, on the same queue and in the same order
 * (agc_gpu_ops cq_save, a DMA_DATA; the compute engine always waits for it, mesa radv_cp_dma.c:67):
 * before each run the run's own dwords, and before each LOAD_SH_REG_INDEX its array (save_points ends
 * a run before one, and after each packet behind which the CP may see an earlier write: shows_writes).
 * The CP and the DMA both read through the GL2 (radv_cmd_buffer.c:1616, "GFX/ACE CP read
 * memory through L2 cache"; DMA_DATA source selector 3). cq_regs_add then reads the copies.
 * Only a buffer that needs a further job is so treated; its last job saves nothing.
 */
#ifndef AGC_CUTS_MUTATION
#define AGC_CUTS_MUTATION 0     /* make check: 1 (m50) a further compute job without the registers' IB, 2 (m51)
				 * the graphics runs chained, not called, 3 (m52) the registers read from the title's
				 * memory after the job, 4 (m53) read by the CPU at the hand-over, 5 (m54) no stop
				 * for a packet not shown to work in a called IB, 6 (m55) a report without the
				 * queues' lock reads the buffers' tables, 7 (m56) a compute run not ended after an
				 * EVENT_WRITE or ACQUIRE_MEM, 8 (m57) four opcodes refused in a called IB, any
				 * other taken, 9 (m58, range_end) a COND_EXEC inside another's range ends the outer one,
				 * 10 (m59) an EVENT_WRITE or a wait let into a called IB whatever its words */
#endif

#define IB_SIZE_MAX 0xfffffu            /* INDIRECT_BUFFER IB_SIZE [19:0] (mesa amdgfxregs.h R_3F3) */

/* The forms of an EVENT_WRITE of n dwords shown to work in a called IB on GFX10 (as shown_in_called_ib, below),
 * by dword 1: EVENT_TYPE [5:0] (gfx10.json VGT_EVENT_TYPE), EVENT_INDEX [11:8] (mesa ac_cmdbuf.h:372).
 * PIXEL_PIPE_STAT_DUMP (0x39, 4 dwords): Mesa writes it from GFX11 on only (radv_query.c:104); our board run
 * shows it (system-cuts cuts-called-pixel-pipe, 2026-12-26). PIXEL_PIPE_STAT_CONTROL (0x38) is not here:
 * only in a queue's preamble (ac_cmdbuf.c:620, 840). */
static bool event_shown(uint32_t body, uint32_t n)
{
	if (n == 4u)                            /* with an address */
		return body == 0x139u ||        /* PIXEL_PIPE_STAT_DUMP, the board */
		       body == 0x115u ||        /* ZPASS_DONE, radv_query.c:102-106 below GFX11 */
		       body == 0x21eu;          /* SAMPLE_PIPELINESTAT, radv_query.c:96-97 */
	if (n != 2u)
		return false;
	switch (body) {
	case 0x407u:                            /* CS_PARTIAL_FLUSH, radv_cs.c:145 */
	case 0x40fu:                            /* VS_PARTIAL_FLUSH, radv_cs.c:136 */
	case 0x410u:                            /* PS_PARTIAL_FLUSH, radv_cs.c:130 */
	case 0x19u:                             /* PIPELINESTAT_START, radv_cs.c:225 */
	case 0x1au:                             /* PIPELINESTAT_STOP, radv_cs.c:231 */
	case 0x24u:                             /* VGT_FLUSH, radv_cs.c:205 */
	case 0x26u:                             /* SQ_NON_EVENT, radv_cmd_buffer.c:7513; in the board's cuts-draw-100 too */
	case 0x2cu:                             /* FLUSH_AND_INV_DB_META, radv_cs.c:103 */
	case 0x2eu:                             /* FLUSH_AND_INV_CB_META, radv_cs.c:92 */
	case 0x31u:                             /* FLUSH_AND_INV_CB_PIXEL_DATA, never Mesa's: the board, cuts-called-cb-data */
		return true;
	}
	return false;
}

/* The same for a wait, by dword 1 (the fields: the walk's OP_WAIT_REG_MEM): always memory (1 << 4), on the ME (ENGINE_SEL 0),
 * operation 0. On a register, on the PFP or with another function: not shown, so stopped */
static bool wait_shown(uint32_t op, uint32_t body)
{
	/* equal, cache policy 3: the board, WAIT_REG_MEM64 (cuts-called-wait-mem, -wait-cpu); title I writes both
	 * sizes with this very word, the 32-bit one not measured by itself */
	if (body == (3u | 1u << 4 | 3u << 25))
		return true;
	/* Mesa's, policy 0: equal, not equal, greater or equal (radv_cs.h:176-179, ac_cmdbuf_cp.c:94); equal also
	 * the gate's, on the board */
	return op == OP_WAIT_REG_MEM && (body == (3u | 1u << 4) || body == (4u | 1u << 4) || body == (5u | 1u << 4));
}

/*
 * Whether packet op is shown to work in a called IB on GFX10. Sources: our board run (above), or mesa
 * 26.2.6 writing it on the GFX ring where a secondary command buffer records it too (called:
 * radv_cmd_buffer.c:10274) or in a generated-commands buffer (called: radv_amdgpu_cs.c:760-771).
 * Not here, so stopped, among the packets the walk accepts:
 *   - COND_WRITE, REWIND, DRAW_INDEX_MULTI_INST: RADV never writes them;
 *   - CONTEXT_CONTROL: only in the queue's own IBs (radv_queue.c:699);
 *   - CLEAR_STATE with another body than the context push (1) and pop (2), the two measured;
 *   - SET_PREDICATION: a secondary sets and ends it within itself; one set in a called run for the
 *     packets of the next is not shown.
 *   - EVENT_WRITE and the waits in any form but those of event_shown and wait_shown.
 * The evidence is per packet. That a base or count one called run sets (SET_BASE, INDEX_BASE,
 * INDEX_BUFFER_SIZE) holds in the next is not measured by itself; SH and context registers are.
 */
static bool shown_in_called_ib(uint32_t op, const uint32_t *w, uint32_t n)
{
	const uint32_t body = n > 1u ? w[1] : 0;
	switch (op) {
	case OP_EVENT_WRITE:
		return AGC_CUTS_MUTATION == 10 || event_shown(body, n);
	case OP_WAIT_REG_MEM:
	case OP_WAIT_REG_MEM64:
		return AGC_CUTS_MUTATION == 10 || wait_shown(op, body);
	/* the board run; SET_UCONFIG_REG* and NUM_INSTANCES also radv_cmd_buffer.c:3299, 4465, 13917 */
	case OP_RELEASE_MEM:
	case OP_DISPATCH_DIRECT:
	case OP_DRAW_INDEX_AUTO:
	case OP_SET_SH_REG:
	case OP_SET_CONTEXT_REG:
	case OP_SET_UCONFIG_REG:
	case OP_SET_UCONFIG_REG_INDEX:
	case OP_NUM_INSTANCES:
	/* the board, a title's forms, each judged by its effect (system-cuts, cuts-called-*, 2026-12-26) */
	case OP_LOAD_SH_REG_INDEX:
	case OP_LOAD_UCONFIG_REG_INDEX:
	case OP_LOAD_CONTEXT_REG_INDEX:         /* offset and value pairs; Mesa: offset and count (ac_cmdbuf_cp.c:579) */
	case OP_ATOMIC_MEM:
	/* mesa */
	case OP_NOP:                            /* radv_cmd_buffer.c:1528 */
	case OP_DRAW_INDEX_2:                   /* radv_cmd_buffer.c:11372 */
	case OP_DRAW_INDIRECT:                  /* radv_cmd_buffer.c:11413 */
	case OP_DRAW_INDEX_INDIRECT:
	case OP_DRAW_INDIRECT_MULTI:            /* radv_cmd_buffer.c:11419 */
	case OP_DRAW_INDEX_INDIRECT_MULTI:
	case OP_DRAW_INDEX_OFFSET_2:            /* radv_dgc.c:1360 */
	case OP_DISPATCH_INDIRECT:              /* radv_cmd_buffer.c:14775 */
	case OP_SET_BASE:                       /* radv_cmd_buffer.c:11920 */
	case OP_INDEX_BASE:                     /* radv_cmd_buffer.c:6040 */
	case OP_INDEX_BUFFER_SIZE:              /* radv_cmd_buffer.c:6044 */
	case OP_WRITE_DATA:                     /* radv_cmd_buffer.c:5253 */
	case OP_COPY_DATA:                      /* radv_cmd_buffer.c:16852 */
	case OP_DMA_DATA:                       /* radv_cp_dma.c:85 */
	case OP_ACQUIRE_MEM:                    /* radv_cs.c:211 */
	case OP_PFP_SYNC_ME:                    /* radv_cs.c:216 */
	case OP_COND_EXEC:                      /* radv_cmd_buffer.c:4885, for GFX1013 (ac_gpu_info.c:960) */
		return true;
	case OP_CLEAR_STATE:                    /* the same board run: sceAgcDcbContextStateOp_0100's push and pop */
		return body == 1u || body == 2u;
	}
	return false;
}

/*
 * AGC_CALLED_PROBE, compile time only: a program built with it names, by a function of its own, more
 * packets to let into a called IB, by opcode and dword 1. system/cq_probe.c (`--cuts called:<packet>:N`)
 * measures them on the board so, and system/test_agc_submit.c walks its buffers. ariel-run is built without it: there is no
 * variable and no option a title's run could set (system/Makefile). ariel_agc_called_gate: the same for a
 * rendering wait's gate.
 */
#ifdef AGC_CALLED_PROBE
bool ariel_agc_called_probe(uint32_t op, uint32_t body);
bool ariel_agc_called_gate(void);
#else
#define ariel_agc_called_probe(op, body) false
#define ariel_agc_called_gate() false
#endif

/* Whether a gate is shown to work in a called IB on gfx1013. Its packets are (agc_submit_gpu.c gate:
 * RELEASE_MEM, WAIT_REG_MEM, PFP_SYNC_ME, COPY_DATA, all in shown_in_called_ib); the whole, held there on a
 * label the CPU writes, passed on the board on 2026-12-26: tests/plans/system-cuts.tests cuts-called-gate
 * and cuts-called-gate-flip. */
#define GATE_SHOWN_IN_CALLED_IB true

/* the first thing of part t not shown to work in a called IB ("What a called run may hold"), NULL for
 * none; its place in the run, or its cut, in *at */
static const char *not_in_called_ib(const struct job *j, const struct part *t, long long *at)
{
	static char name[96];                   /* the graphics worker's alone */
	for (unsigned p = t->p0; p < t->p1 && AGC_CUTS_MUTATION != 5; p++) {
		const struct piece *pc = &j->pieces[p];
		const uint32_t *b = (const uint32_t *)(uintptr_t)pc->va;
		for (uint32_t i = 0, n; i < pc->dw; i += n) {
			*at = i;
			if (!(n = packet_dwords(b + i, pc->dw - i)))
				return "a packet that changed since the walk";
			const uint32_t op = n == 1u ? OP_NOP : (b[i] >> 8) & 0xffu;
#if AGC_CUTS_MUTATION == 8      /* control (make check, test_agc_submit_m57) */
			if (op != OP_CLEAR_STATE && op != OP_CONTEXT_CONTROL && op != OP_SET_PREDICATION && op != OP_REWIND)
				continue;
#endif
			const uint32_t body = n > 1u ? b[i + 1] : 0, event = body & 0x3fu;
			if (!shown_in_called_ib(op, b + i, n) && !ariel_agc_called_probe(op, body)) {
				int k = snprintf(name, sizeof name, "the packet %s (%#x)", op_name(op), op);
				if (op == OP_EVENT_WRITE || op == OP_WAIT_REG_MEM || op == OP_WAIT_REG_MEM64)
					snprintf(name + k, sizeof name - (size_t)k, " with dword 1 %#x%s", body,
						 op != OP_EVENT_WRITE ? "" : event == 0x39u ? ", PIXEL_PIPE_STAT_DUMP" :
						 event == 0x38u ? ", PIXEL_PIPE_STAT_CONTROL" :
						 event == 0x31u ? ", FLUSH_AND_INV_CB_PIXEL_DATA" : "");
				return name;
			}
		}
		if (pc->cut < 0 || pc->cut == t->hold)
			continue;
		*at = pc->cut;
		if (j->cuts[pc->cut].wait && !GATE_SHOWN_IN_CALLED_IB && !ariel_agc_called_gate())
			return "a rendering wait (its gate)";
		if (j->cuts[pc->cut].decompress)
			return "a flip with a DCC decompress pass";
	}
	return NULL;
}

/* ibs[from, to) of part t replaced by one IB that calls them in order; the entries left before `to` */
static unsigned call_ibs(const struct job *j, const struct part *t, struct agc_ib *ibs, unsigned from, unsigned to)
{
	const unsigned dw = (to - from) * 4u;
	uint32_t *w = dw <= IB_SIZE_MAX ? malloc(dw * 4ull) : NULL;
	if (!w)
		job_stop(j, dw <= IB_SIZE_MAX ? "no memory for the calls of the buffer's runs" :
			    "the calls of the buffer's runs do not fit one IB (IB_SIZE, 20 bits)", dw);
	long long at = 0;
	const char *what = not_in_called_ib(j, t, &at);
	if (what) {
		char why[256];
		snprintf(why, sizeof why, "%s in a buffer of more runs than one job takes, whose runs are called from one IB "
			 "(whether it works there on gfx1013 is not measured)", what);
		job_stop(j, why, at);
	}
	for (unsigned p = t->p0; p < t->p1; p++)
		if (cond_exec_past(&j->pieces[p]))
			job_stop(j, "a COND_EXEC's range goes past its run, in a buffer whose runs are called (what the CP "
				    "skips after a called IB's end is not known)", p);
	for (unsigned i = from, k = 0; i < to; i++) {
		if (ibs[i].dw > IB_SIZE_MAX)
			job_stop(j, "a run of more dwords than IB_SIZE holds", ibs[i].dw);
		w[k++] = PM4_PKT3(OP_INDIRECT_BUFFER, 2);
		w[k++] = (uint32_t)ibs[i].va;
		w[k++] = (uint32_t)(ibs[i].va >> 32);
#if AGC_CUTS_MUTATION == 2      /* control (make check, test_agc_submit_m51): CHAIN [20], which never returns */
		w[k++] = ibs[i].dw | 1u << 20;
#else
		w[k++] = ibs[i].dw;
#endif
	}
	int r = ariel_agc_gpu()->cmd_ib(0, w, dw, &ibs[from]);
	free(w);
	if (r)
		job_stop(j, "the IB that calls the buffer's runs could not be made", r);
	return from + 1u;
}

/*
 * ARIEL_AGC_NOP_WORK, just before the kernel gets part t of buffer j. The title's CPU or another job may
 * have written into the commands since the walk (a part behind a wait carried on the CPU goes much
 * later), so nop_work_same stops by name unless every packet of the part is still the one the walk
 * accepted: whatever the walk refuses cannot come back, with no list of it here. A NOP's body may differ:
 * titles keep their labels there (sceAgcGetDataPacketPayloadAddress).
 *
 * nop_work_scan stops on what the accepted packets do that the comparison cannot show, from this part to
 * the buffer's end:
 *   - a COND_EXEC whose range does not end between two packets of its own run (the CP would go on in a
 *     packet's body; a cut or a jump taken out of the runs shifts the dwords it counts). A range over an
 *     interrupt release stops too, though the CP could follow it: the release ends the run;
 *   - a write of a register that starts work, or may (k_start_regs), by SET_*, LOAD_* or DMA_DATA; the
 *     walk itself stops a WRITE_DATA, COPY_DATA or COND_WRITE to a register. A LOAD_*'s register array is
 *     read here, not at the walk;
 *   - a write to memory (gpu_write) that lands on a run of a buffer still queued on any queue, this one
 *     included, except inside one NOP's body: it could land after the comparison.
 * Not seen: a write to a buffer handed over after its writer's job went to the kernel, when it lands after
 * that buffer's own comparison; the title's CPU writing after the comparison, or between the walk's reading
 * of a packet and the copy at the walk's end; a write to a register array (LOAD_*) after the scan.
 */
/* gfx10.json; whether writing one of them alone starts a program on gfx1013 is not known */
static const struct { uint32_t reg; const char *name; } k_start_regs[] = {
	{ 0x287f0, "VGT_DRAW_INITIATOR" }, { 0xb800, "COMPUTE_DISPATCH_INITIATOR" },
	{ 0xb8ac, "COMPUTE_RELAUNCH" }, { 0xb8b8, "COMPUTE_RELAUNCH2" },
};

/* the first of k_start_regs in the len bytes of registers at byte address `at`, or NULL */
static const char *start_reg(uint64_t at, uint64_t len)
{
	for (unsigned k = 0; k < sizeof k_start_regs / sizeof k_start_regs[0]; k++)
		if (at < k_start_regs[k].reg + 4u && k_start_regs[k].reg < at + len)
			return k_start_regs[k].name;
	return NULL;
}

/* the one of k_start_regs that the packet w writes, or NULL */
static const char *start_reg_written(const uint32_t *w, uint32_t op, uint32_t n)
{
	/* the spaces' bases: mesa sid.h SI_SH_REG_OFFSET, SI_CONTEXT_REG_OFFSET, CIK_UCONFIG_REG_OFFSET */
	const uint32_t base = op == OP_SET_SH_REG || op == OP_LOAD_SH_REG_INDEX ? 0xb000u :
			      op == OP_SET_CONTEXT_REG || op == OP_LOAD_CONTEXT_REG_INDEX ? 0x28000u : 0x30000u;
	const char *name = NULL;
	switch (op) {
	case OP_SET_SH_REG:
	case OP_SET_CONTEXT_REG:
	case OP_SET_UCONFIG_REG:
	case OP_SET_UCONFIG_REG_INDEX:
		return start_reg(base + (w[1] & 0xffffu) * 4u, (n - 2u) * 4u);
	case OP_LOAD_SH_REG_INDEX:
	case OP_LOAD_CONTEXT_REG_INDEX:
	case OP_LOAD_UCONFIG_REG_INDEX: {
		const uint64_t va = (uint64_t)(w[1] & ~3u) | (uint64_t)w[2] << 32;
		const uint32_t *pairs = (const uint32_t *)(uintptr_t)va;
		const struct agc_ctx_mem *m = ctx_mem();
		if (m && va == m->list_va)
			return NULL;            /* the system's own list (load_regs), not at its CPU address */
		for (uint32_t k = 0; k < (w[4] & 0x3fffu) && !name; k++)
			name = start_reg(base + (uint64_t)pairs[2 * k] * 4u, 4);
		return name;
	}
	case OP_DMA_DATA:
		/* DAS [27]: the destination is a register. Whether its address counts bytes or dwords is not
		 * read in a source: both are tested */
		if (!(w[6] >> 27 & 1u))
			return NULL;
		name = start_reg(w[4], w[6] & 0x3ffffffu);
		return name ? name : start_reg((uint64_t)w[4] * 4u, w[6] & 0x3ffffffu);
	}
	return NULL;
}

/* the bytes of memory at *va that the packet w writes (the fields: walk_buf's checks), 0 for none */
static uint64_t gpu_write(const uint32_t *w, uint32_t op, uint32_t n, uint64_t *va)
{
	unsigned lo = 0;                /* the dword of the address */
	uint64_t len = 0;
	switch (op) {
	case OP_WRITE_DATA:
		lo = 2, len = (n - 4u) * 4u;
		break;
	case OP_RELEASE_MEM: {
		const uint32_t dsel = w[2] >> 29;
		lo = 3, len = dsel == 1u ? 4u : dsel ? 8u : 0u;
		break;
	}
	case OP_EVENT_WRITE:            /* with an address: PIXEL_PIPE_STAT_DUMP's extent, the largest known here */
		lo = 2, len = n == 4u ? 15u * 16u + 8u : 0u;
		break;
	case OP_DMA_DATA:
		lo = 4, len = (w[6] >> 27 & 1u) || ((w[1] >> 20) & 3u) % 3u ? 0u : w[6] & 0x3ffffffu;
		break;
	case OP_COPY_DATA:
		lo = 4, len = (w[1] >> 16 & 1u) ? 8u : 4u;
		break;
	case OP_COND_WRITE:
		lo = 6, len = 4;
		break;
	case OP_ATOMIC_MEM:
		lo = 2, len = (w[1] & 0x20u) ? 8u : 4u;
		break;
	}
	if (len)
		*va = (uint64_t)w[lo] | (uint64_t)w[lo + 1u] << 32;
	return len;
}

/* the dwords of the packet at w, `left` to its run's end; 0 when no whole packet starts there (in an
 * accepted copy only when the title wrote between the walk and the copy) */
static uint32_t packet_dwords(const uint32_t *w, uint32_t left)
{
	const uint32_t n = ((w[0] >> 16) & 0x3fffu) + 2u;
	if (w[0] == NOP_PAD)
		return 1;
	return w[0] >> 30 != 3u || n > left || (n == 0x4001u && ((w[0] >> 8) & 0xffu) == OP_NOP) ? 0 : n;
}

/* whether [va, va + len) lies in the body of one NOP of the run pc, whose accepted dwords are b */
static bool in_nop_body(const struct piece *pc, const uint32_t *b, uint64_t va, uint64_t len)
{
	for (uint32_t i = 0, n; i < pc->dw && (n = packet_dwords(b + i, pc->dw - i)); i += n) {
		const uint64_t body = pc->va + (i + 1u) * 4ull, end = pc->va + (i + n) * 4ull;
		if (va < end)
			return ((b[i] >> 8) & 0xffu) == OP_NOP && va >= body && va + len <= end;
	}
	return false;
}

/* whether a write to [va, va + len) changes the commands of a buffer still queued on any queue */
static bool writes_commands(uint64_t va, uint64_t len)
{
	bool hit = false;
	pthread_mutex_lock(&g_qlock);
	for (unsigned q = 0; q < AGC_QUEUES && !hit; q++) {
		const struct subq *sq = q ? &g_cq[q - 1] : &g_gfx;
		for (unsigned k = 0; k < sq->n && !hit; k++) {
			const struct job *j = &sq->q[(sq->head + k) % QUEUE_LEN];
			const uint32_t *b = j->accepted;
			for (unsigned p = 0; p < j->npieces && !hit; b += j->pieces[p++].dw) {
				const struct piece *pc = &j->pieces[p];
				hit = va < pc->va + pc->dw * 4ull && pc->va < va + len && !in_nop_body(pc, b, va, len);
			}
		}
	}
	pthread_mutex_unlock(&g_qlock);
	return hit;
}

/* whether `count` dwords from w, `left` to the run's end, are whole packets */
static bool whole_packets(const uint32_t *w, uint32_t left, uint32_t count)
{
	uint32_t i = 0;
	for (uint32_t n; i < count; i += n)
		if (i >= left || !(n = packet_dwords(w + i, left - i)))
			return false;
	return i == count;
}

static void nop_work_scan(const struct job *j, const struct part *t)
{
	const uint32_t *b = j->accepted;
	for (unsigned p = 0; p < j->npieces; b += j->pieces[p++].dw) {
		const struct piece *pc = &j->pieces[p];
		for (uint32_t i = 0, n; p >= t->p0 && i < pc->dw; i += n) {
			const uint32_t *w = b + i, op = (w[0] >> 8) & 0xffu;
			const char *what = NULL, *reg = "";
			uint64_t va = 0, len;
			n = packet_dwords(w, pc->dw - i);
			if (n == 1u)
				continue;
			if (!n)
				what = "the commands changed while they were handed over";
			else if (nop_is_draw(op) || is_dispatch(op))
				what = "a draw or dispatch written while the buffer was handed over";
			else if (op == OP_COND_EXEC && !whole_packets(w + n, pc->dw - i - n, w[4] & 0x3fffu))
				what = "a COND_EXEC's range ends inside a packet or past its run";
			else if ((reg = start_reg_written(w, op, n)))
				what = "the buffer writes the register ";
			else if ((len = gpu_write(w, op, n, &va)) && writes_commands(va, len))
				what = "a write into the commands of a queued buffer";
			if (!what)
				continue;
			char why[200];
			snprintf(why, sizeof why, "ARIEL_AGC_NOP_WORK: %s%s (%#x at %#" PRIx64 ")", what, reg ? reg : "", w[0],
				 pc->va + (uint64_t)i * 4u);
			job_stop(j, why, i);
		}
	}
}

/* the last check before the kernel gets part t: its packets in memory are the accepted ones. The stop
 * names the dword in the buffer handed over, or in its run of a jump's target */
static void nop_work_same(const struct job *j, const struct part *t)
{
	const uint32_t *b = j->accepted;
	for (unsigned p = 0; p < t->p1 && AGC_NOP_WORK_MUTATION != 3; b += j->pieces[p++].dw) {
		const struct piece *pc = &j->pieces[p];
		const volatile uint32_t *now = (const volatile uint32_t *)(uintptr_t)pc->va;
		for (uint32_t i = 0, k = 0, end = 0; p >= t->p0 && i < pc->dw; i++) {
			if (i == end) {         /* a packet: k the dwords of it to compare */
				const uint32_t n = packet_dwords(b + i, pc->dw - i);
				end = i + n;
				k = i + (((b[i] >> 8) & 0xffu) == OP_NOP ? 1u : n);
			}
			const uint32_t v = now[i];
			if (i >= k || v == b[i])
				continue;
			const uint64_t va = pc->va + i * 4ull, from = va - j->va < j->dw * 4ull ? j->va : pc->va;
			char why[200];
			snprintf(why, sizeof why, "ARIEL_AGC_NOP_WORK: a packet changed since the walk accepted it: dword %u from "
				 "%#" PRIx64 " was %#x, is %#x", (uint32_t)((va - from) / 4u), from, b[i], v);
			job_stop(j, why, i);
		}
	}
}

/* the registers and bases a compute buffer has set in its jobs so far, as the GPU read them ("A job past
 * the kernel's IB limit") */
struct cq_regs {
	uint32_t val[0x400], base[2][4];
	bool set[0x400], base_set[2];
	uint64_t at, skip_end;          /* the dwords of the runs so far; the furthest end of a COND_EXEC's range */
};

/* a run's save in the job being made: the copies' places, and the words of the LOAD_SH_REG_INDEX the run
 * begins with as the CPU read them for the array's copy (load[4] 0: none) */
struct cq_saved {
	unsigned piece;
	uint32_t *run, *array, load[5];
};

/*
 * Whether the CP may see, in the packets behind this one, a write it could not count on before it: the
 * next packets need a copy of their own. Of the packets the walk lets a compute buffer hold:
 *   - WAIT_REG_MEM, WAIT_REG_MEM64, REWIND: the CP waits for memory, or for its VALID bit;
 *   - EVENT_WRITE: CS_PARTIAL_FLUSH waits for the dispatches (mesa 26.2.6 radv_cs.c:143-146); any
 *     other event is taken the same, a copy more and nothing else;
 *   - ACQUIRE_MEM: the caches' part of that barrier ("Flush caches. This doesn't wait for idle.",
 *     ac_cmdbuf_cp.c:419), so a finished write may be seen only behind it.
 * The others hold back nothing but themselves. RELEASE_MEM writes later, at the end of the pipe: RADV
 * puts a WAIT_REG_MEM behind it to wait (radv_cs.c:193-199). WRITE_DATA, COPY_DATA, DMA_DATA, COND_WRITE
 * and ATOMIC_MEM make their own write only: into their own run it stops in cq_regs_add, into a later
 * one it comes before that run's copy.
 */
static bool shows_writes(uint32_t op)
{
	return op == OP_WAIT_REG_MEM || op == OP_WAIT_REG_MEM64 || op == OP_REWIND ||
	       ((op == OP_EVENT_WRITE || op == OP_ACQUIRE_MEM) && AGC_CUTS_MUTATION != 7);
}

/*
 * The pieces of compute buffer j with a run ended before each LOAD_SH_REG_INDEX and after each packet
 * of shows_writes, except in a COND_EXEC's range (whether the CP goes on with the range in the next IB
 * is not known; what needs a new run there stops in cq_regs_add). Each run more costs its job two IBs,
 * so such a buffer may take more jobs. The parts before the last wait carried on the CPU keep their runs
 * and are not saved (*save_from, the first piece after it): they are the buffer's opening, which sets no
 * register (keeps_opening). NULL: no memory.
 */
static struct piece *save_points(const struct job *j, unsigned *npieces, unsigned *save_from)
{
	struct piece *out = NULL;
	unsigned k = 0, opening = 0;            /* the pieces up to the last wait carried on the CPU */
	for (unsigned p = 0; p < j->npieces; p++)
		if (j->pieces[p].cut >= 0 && j->cuts[j->pieces[p].cut].hold)
			opening = p + 1u;
	for (unsigned pass = 0; pass < 2; pass++) {     /* count, then write */
		if (pass && !(out = malloc((k + 1u) * sizeof *out)))
			return NULL;
		k = 0;
		uint64_t at = 0, skip_end = 0;
		for (unsigned p = 0; p < j->npieces; at += j->pieces[p++].dw) {
			if (p == opening)
				*save_from = k;
			const struct piece *pc = &j->pieces[p];
			const uint32_t *b = (const uint32_t *)(uintptr_t)pc->va;
			uint32_t from = 0;
			bool after = false;
			for (uint32_t i = 0, n; i < pc->dw && (n = packet_dwords(b + i, pc->dw - i)); i += n) {
				const uint32_t op = n == 1u ? OP_NOP : (b[i] >> 8) & 0xffu;
				if (i > from && (after || op == OP_LOAD_SH_REG_INDEX) && at + i >= skip_end) {
					if (pass)
						out[k] = (struct piece){ pc->va + from * 4ull, i - from, -1 };
					k++;
					from = i;
				}
				after = p >= opening && shows_writes(op);
				if (op == OP_COND_EXEC && n == 5u)
					skip_end = range_end(skip_end, at + i + n + (b[i + 4] & 0x3fffu));
			}
			if (pass)
				out[k] = (struct piece){ pc->va + from * 4ull, pc->dw - from, pc->cut };
			k++;
		}
	}
	if (opening == j->npieces)
		*save_from = k;
	*npieces = k;                   /* j's own number may be the caller's: read above until here */
	return out;
}

/* the IB that saves run `piece` of j, made just before the job of its part is handed over */
static void save_run(const struct job *j, unsigned piece, bool first, struct cq_saved *s, struct agc_ib *ib)
{
	const struct piece *pc = &j->pieces[piece];
	const uint32_t *b = (const uint32_t *)(uintptr_t)pc->va;
	memset(s, 0, sizeof *s);
	s->piece = piece;
	if (packet_dwords(b, pc->dw) == 5u && ((b[0] >> 8) & 0xffu) == OP_LOAD_SH_REG_INDEX)
		memcpy(s->load, b, sizeof s->load);
	const uint64_t va[2] = { pc->va, (uint64_t)(s->load[1] & ~3u) | (uint64_t)s->load[2] << 32 };
	const uint32_t bytes[2] = { pc->dw * 4u, (s->load[4] & 0x3fffu) * 8u };
	uint32_t *cpu[2] = { NULL, NULL };
	int r = ariel_agc_gpu()->cq_save(j->queue, first, va, bytes, ib, cpu);
	if (r)
		job_stop(j, "the IB that saves a run's registers for the buffer's next job could not be made", r);
	s->run = cpu[0], s->array = cpu[1];
#if AGC_CUTS_MUTATION == 4      /* control (make check, test_agc_submit_m53) */
	s->run = malloc(bytes[0]), s->array = malloc(bytes[1] + 4u);    /* never freed: the control only */
	memcpy(s->run, b, bytes[0]);
	memcpy(s->array, (const void *)(uintptr_t)va[1], bytes[1]);
#endif
}

/*
 * The registers a run of a finished job set, from its save. A register that starts work is left out
 * (k_start_regs: the CP or the dispatch packet writes it). Stops by name where the values are not
 * known: a register packet the CP may have skipped, a DMA into registers, a packet of the run that
 * writes into the run after it was saved, a LOAD_SH_REG_INDEX whose array was not saved (its words
 * changed between the hand-over and the CP), a packet of shows_writes that does not end its run (in a
 * COND_EXEC's range, or written after the hand-over). Not seen: a write by a dispatch, another queue or the CPU
 * into a run the CP is already in, when no packet of shows_writes lies between that point and the
 * packet written. Nothing in the buffer orders such a write before the CP's read of the packet.
 */
static void cq_regs_add(struct cq_regs *g, const struct job *j, const struct cq_saved *s)
{
	const struct piece *pc = &j->pieces[s->piece];
	const uint32_t *b = AGC_CUTS_MUTATION == 3 ? (const uint32_t *)(uintptr_t)pc->va : s->run;
	for (uint32_t i = 0, n; i < pc->dw; i += n) {
		const uint32_t *k = b + i, op = (k[0] >> 8) & 0xffu;
		if (!(n = packet_dwords(k, pc->dw - i)))
			job_stop(j, "the buffer's packets changed before the GPU read them", i);
		if (n == 1u)
			continue;
		uint64_t va = 0, len = gpu_write(k, op, n, &va);
		if (len && va < pc->va + pc->dw * 4ull && pc->va < va + len && !in_nop_body(pc, b, va, len))
			job_stop(j, "a packet that writes into its own run, before the point where the buffer goes on in another job "
				    "(what the CP read there is not known)", i);
		const bool state = op == OP_SET_SH_REG || op == OP_LOAD_SH_REG_INDEX || op == OP_SET_BASE;
		if (state && g->at + i < g->skip_end)
			job_stop(j, "a register packet in a COND_EXEC's range, before the point where the buffer goes on in "
				    "another job (whether the CP skipped it is not known)", i);
		if (shows_writes(op) && i + n < pc->dw)
			job_stop(j, "a wait or a flush inside a COND_EXEC's range, or written after the hand-over, before the point "
				    "where the buffer goes on in another job (a packet behind it may have been written meanwhile)", i);
		if (op == OP_SET_SH_REG) {
			for (uint32_t r = 0; r + 2u < n; r++)
				if ((k[1] & 0xffffu) + r < 0x400u)
					g->val[(k[1] & 0xffffu) + r] = k[2 + r], g->set[(k[1] & 0xffffu) + r] = true;
		} else if (op == OP_LOAD_SH_REG_INDEX) {
			if (i || memcmp(k, s->load, sizeof s->load))
				job_stop(j, "a LOAD_SH_REG_INDEX written after the hand-over, before the point where the buffer goes on "
					    "in another job (its array was not saved)", i);
			const uint32_t *pairs = AGC_CUTS_MUTATION == 3 ?
				(const uint32_t *)(uintptr_t)((uint64_t)(k[1] & ~3u) | (uint64_t)k[2] << 32) : s->array;
			for (uint32_t r = 0; r < (k[4] & 0x3fffu); r++)
				if (pairs[2 * r] < 0x400u)
					g->val[pairs[2 * r]] = pairs[2 * r + 1], g->set[pairs[2 * r]] = true;
		} else if (op == OP_SET_BASE) {
			memcpy(g->base[k[0] >> 1 & 1u], k, sizeof g->base[0]);
			g->base_set[k[0] >> 1 & 1u] = true;
		} else if (op == OP_COND_EXEC) {
			g->skip_end = range_end(g->skip_end, g->at + i + n + (k[4] & 0x3fffu));
		} else if (op == OP_DMA_DATA && (k[6] >> 27 & 1u)) {
			job_stop(j, "a DMA_DATA into registers, before the point where the buffer goes on in another job", i);
		}
	}
	g->at += pc->dw;
}

/* those registers as packets into w (room for CQ_REG_DW dwords); the dwords written. Stops by name when
 * skipped dwords may reach into the next job */
#define CQ_REG_DW (0x400u / 2u * 3u + 2u * 4u)  /* every second register, three dwords each, and the two bases */
static unsigned cq_registers(const struct job *j, const struct cq_regs *g, uint32_t *w)
{
	if (g->skip_end > g->at)
		job_stop(j, "a COND_EXEC's range reaches past the point where the buffer goes on in another job",
			 (long long)g->at);
	unsigned dw = 0;
	for (uint32_t r = 0, n; r < 0x400u; r += n + 1u) {
		for (n = 0; r + n < 0x400u && g->set[r + n] && !start_reg(0xb000u + (r + n) * 4u, 4); n++)
			w[dw + 2u + n] = g->val[r + n];
		if (n) {
			w[dw] = PM4_PKT3(OP_SET_SH_REG, n);
			w[dw + 1u] = r;
			dw += 2u + n;
		}
	}
	for (unsigned t = 0; t < 2; t++)
		if (g->base_set[t]) {
			memcpy(w + dw, g->base[t], sizeof g->base[t]);
			dw += 4u;
		}
	return dw;
}

/* for the log: what a part after the buffer's first is */
static const char *part_name(const struct part *t, unsigned nth)
{
	return t->resumed ? " (going on after a full job)" : nth ? " (a part after a wait carried on the CPU)" : "";
}

/* one graphics job: the pieces and cuts of part t, then (W-A) the wait carried on the CPU after it */
/* returns the part's GPU time (ns) for place_add: its start to end stamp less its gates' held spans;
 * -1 when a stamp is missing or the stamps are off */
static int64_t gfx_part(struct subq *sq, const struct job *j, const struct part *t, unsigned nth)
{
	const struct agc_gpu_ops *g = ariel_agc_gpu();
	static struct agc_ib *ibs;      /* this worker's alone */
	static unsigned ibs_cap;
	unsigned n = 0, ntrace = 0;
	int r;
	/* the two stamps, the preamble, and a run, a pass and a mark per piece; the trace fits AGC_MAX_IBS */
	unsigned need = 3u + 3u * (t->p1 - t->p0);
	if (need < AGC_MAX_IBS)
		need = AGC_MAX_IBS;
	if (need > ibs_cap) {
		struct agc_ib *to = realloc(ibs, need * sizeof *ibs);
		if (!to)
			job_stop(j, "no memory for the list of the buffer's IBs", need);
		ibs = to, ibs_cap = need;
	}
	if (t->k1 - t->k0 > AGC_MAX_SLOTS)
		job_stop(j, "more cuts in one job than the system's slots number", t->k1 - t->k0);
	/* GPU time per frame (sdk/PROPOSAL-gpu-frame-time.md): the start stamp first, bottom of pipe */
	const bool stamps = g->stamp_ib && g->stamp;
	static bool source_set;         /* this worker's alone: the CPU flips' source, once (3A) */
	if (stamps && !source_set) {
		ariel_videoout_gpu_source(gpu_take);
		source_set = true;
	}
	if (stamps && (r = g->stamp_ib(false, &ibs[n++])))
		job_stop(j, "the start stamp could not be made", r);
	if ((r = g->preamble(&ibs[n++])))
		job_stop(j, "the system's preamble could not be made", r);
	const unsigned first = n;
	if (trace_on())
		g->trace_reset();
	const uint32_t value = part_value(sq, j);
	for (unsigned p = t->p0; p < t->p1; p++) {
		add_run(j, &j->pieces[p], ibs, &n, &ntrace);
		if (j->pieces[p].cut < 0 || (int)j->pieces[p].cut == t->hold)
			continue;
		unsigned k = (unsigned)j->pieces[p].cut, s = slot_of(t, k);
		const struct cut *c = &j->cuts[k];
		trace_room(j, n, 3);    /* a pass, a mark, the end stamp */
		if (c->flip && c->decompress && (r = g->decompress(s, &c->target, &ibs[n++])))
			job_stop(j, "the DCC decompress pass could not be made", r);
		if (c->flip && c->decompress && j->serial <= LOGGED)
			printf("[agcdriver] buffer #%u: cut %u: the DCC decompress pass of display buffer %d (%ux%u, DCC %#"
			       PRIx64 " +%#" PRIx64 ") before its flip\n", j->serial, k, c->index, c->target.width,
			       c->target.height, c->target.dcc_va, c->target.dcc_bytes);
		if ((r = c->wait ? g->gate(s, value, &ibs[n++]) : g->mark(s, value, &ibs[n++])))
			job_stop(j, c->wait ? "a gate could not be made" : "a mark could not be made", r);
	}
	if (n + stamps > AGC_MAX_IBS)
		n = call_ibs(j, t, ibs, first, n);
	if (stamps && (r = g->stamp_ib(true, &ibs[n++])))
		job_stop(j, "the end stamp could not be made", r);
	bool started = false;
	unsigned next_cut = t->k0;
	unsigned gates = 0;             /* 1 + the last gate's slot */
	for (unsigned k = t->k0; k < t->k1; k++) {
		const unsigned s = slot_of(t, k);
		const uint32_t bit = 1u << (s % 32u), was = g_gate_bits[s / 32u];
		__atomic_store_n(&g_gate_bits[s / 32u], j->cuts[k].wait ? was | bit : was & ~bit, __ATOMIC_RELAXED);
		if (j->cuts[k].wait)
			gates = s + 1u;
	}
	uint64_t seq = 0, t0 = now_ns(), last = t0;
	/* published before the submission (M1): a stop or a close from here on opens its gates first;
	 * published after it, a close inside the ioctl left the gates closed. A gate opened before the
	 * submission is passed (WAIT_REG_MEM equal to this buffer's serial). With the process ending
	 * (ariel_agc_submit_exiting) the worker opens them itself: the close and this buffer each
	 * store, then load the other's flag (seq_cst), so at least one of them sees the other. */
	publish_gates(value, gates);
	if (__atomic_load_n(&g_exiting, __ATOMIC_SEQ_CST))
		ariel_agc_submit_open_gates();
	if (__builtin_expect(g_nop_work, false)) {
		nop_work_scan(j, t);
		nop_work_same(j, t);
	}
	final_gate(sq);                 /* fix B: nothing more to the kernel once the exit waits for it */
	if ((r = g->submit(ibs, n, &seq))) {
		__atomic_store_n(&sq->submitting, 0u, __ATOMIC_RELEASE);    /* fix B: nothing in flight */
		job_stop(j, submit_refused(r), r);
	}
	fence_set(sq, j, seq);          /* fix A: a stop on this worker waits for it (settle_stop) */
	for (unsigned k = t->k0; k < t->k1; k++) {
		const struct cut *c = &j->cuts[k];
		const unsigned s = slot_of(t, k);
		if (c->wait) {
			/* the cuts before it are carried out (their flips submitted): hold the GPU until the
			 * buffer is off the screen and in no flip not yet shown; not once the process is
			 * ending (its gates are open) */
			uint64_t w0 = now_ns();
			while (!__atomic_load_n(&g_exiting, __ATOMIC_ACQUIRE) &&
			       ariel_videoout_buffer_busy((int)c->handle, c->index)) {
				if (now_ns() - w0 > CUT_TIMEOUT_NS) {
					g->open_gate(s, value);
					printf("[agcdriver] buffer #%u: cut %u (dword %u): port %u buffer %d still on the screen "
					       "or in a flip after 2 s (gate opened)\n", j->serial, k, c->end, c->handle, c->index);
					job_stop(j, "a rendering wait on a buffer that does not leave the screen", c->index);
				}
				struct timespec ts = { 0, 100000 };
				nanosleep(&ts, NULL);
			}
			g->open_gate(s, value);
			last = now_ns();
			if (j->serial <= LOGGED)
				printf("[agcdriver] buffer #%u: cut %u (wait for buffer %d) gate opened after %" PRIu64
				       " us, held %" PRIu64 " us\n", j->serial, k, c->index, (last - t0) / 1000u,
				       (last - w0) / 1000u);
			continue;
		}
		while (g->label(s) != value) {
			if (now_ns() - last > CUT_TIMEOUT_NS) {
				char in[64] = "";
				if (c->where)
					snprintf(in, sizeof in, " of the jump target %#" PRIx64, c->where);
				printf("[agcdriver] buffer #%u: cut %u of %u (dword %u%s) not reached in 2 s\n", j->serial, k,
				       j->ncuts, c->end, in);
				print_waits(j);
				print_jumps(j);
				print_tess(j);
				trace_report(j);
				ariel_agc_stop_dump(j->queue, j->serial, "a cut not reached in 2 s");  /* before the teardown */
				job_stop(j, "the GPU did not reach a cut in 2 s (its waits above); look at the kernel's messages",
					 k);
			}
			struct timespec ts = { 0, 50000 };
			nanosleep(&ts, NULL);
		}
		last = now_ns();
		uint64_t extra = 0;
		bool extra_known = true;
		if (c->flip && c->decompress) {
			uint64_t ns[2];
			bool got = !g->decompress_time(s, ns);
			pthread_mutex_lock(&g_slock);
			if (got) {
				span_add(&g_dec_flush, ns[0]);
				span_add(&g_dec_pass, ns[1]);
			} else {
				g_dec_missing++;
			}
			pthread_mutex_unlock(&g_slock);
			extra = got ? ns[1] : 0;
			extra_known = got;
		}
		/* the frame closed at a flip's mark goes with the flip (step 2): no GPU time when the
		 * stamps are off */
		uint32_t gpu_ns = 0, gpu_extra = 0, gpu_flags = 0;
		if (stamps) {
			struct agc_gpu_frame f;
			pthread_mutex_lock(&g_split_mu);
			gpu_catch_up(j, t->k0, g, &started, &next_cut, k);
			next_cut = k + 1;
			bool closed = ariel_agc_split_mark(&g_split, g->stamp(AGC_STAMP_MARK(s)), c->flip, extra,
							   extra_known, &f);
			pthread_mutex_unlock(&g_split_mu);
			if (closed) {
				gpu_frame_closed(&f);
				ariel_agc_gpu_frame_flip(&f, &gpu_ns, &gpu_extra, &gpu_flags);
			}
		}
		if (c->flip) {
			if ((r = ariel_videoout_submit_flip_gpu((int)c->handle, c->index, (int)c->mode, c->arg, gpu_ns, gpu_extra,
								gpu_flags)))
				job_stop(j, "the flip at the GPU's point was refused (not measured)", r);
		} else {
			ariel_agc_eop_interrupt(0, c->context);
		}
		if (j->serial <= LOGGED)
			printf("[agcdriver] buffer #%u: cut %u (%s) reached after %" PRIu64 " us\n", j->serial, k,
			       c->flip ? "flip" : "interrupt", (last - t0) / 1000u);
	}
	bool pending = true;
	if (t->hold >= 0)               /* W-A: the wait after this job, its fence taken meanwhile */
		hold_poll(sq, j, (unsigned)t->hold, seq, &pending, last);
	r = pending ? g->wait(seq, CUT_TIMEOUT_NS) : 0;
	if (r == 1)
		fence_stop(j, r);
	if (r)
		fence_failed(j, r);
	__atomic_store_n(&sq->seq_seen, seq, __ATOMIC_RELEASE);    /* fix B: no exit waits for it */
	if (stamps) {           /* the gates after the last mark, then the job's end */
		pthread_mutex_lock(&g_split_mu);
		gpu_catch_up(j, t->k0, g, &started, &next_cut, t->k1);
		ariel_agc_split_end(&g_split, g->stamp(AGC_STAMP_END));
		pthread_mutex_unlock(&g_split_mu);
	}
	int64_t part_ns = -1;
	if (stamps) {
		uint64_t s0 = g->stamp(AGC_STAMP_START), s1 = g->stamp(AGC_STAMP_END), held = 0;
		bool ok = s0 && s1 >= s0;
		for (unsigned k = t->k0; k < t->k1 && ok; k++) {
			if (!j->cuts[k].wait || (int)k == t->hold)
				continue;
			uint64_t b0 = g->stamp(AGC_STAMP_GATE_BEFORE(slot_of(t, k))), b1 = g->stamp(AGC_STAMP_GATE_AFTER(slot_of(t, k)));
			/* as ariel_agc_split_gate: an after stamp not past the before one (the gate was open,
			 * its top-of-pipe stamp landed before the draws ahead of it retired) held nothing */
			ok = b0 && b1;
			held += b1 > b0 ? b1 - b0 : 0;
		}
#if AGC_PLACE_MUTATION == 1             /* control (make check): the waits held on the CPU not taken out */
		held = 0;
#endif
		if (ok && held <= s1 - s0)
			part_ns = (int64_t)(s1 - s0 - held);
	}
	__atomic_store_n(&g_inflight_gates, 0u, __ATOMIC_RELEASE);
	pthread_mutex_lock(&g_slock);
	span_add(&g_job_span, now_ns() - t0);
	pthread_mutex_unlock(&g_slock);
	if (j->serial <= LOGGED)
		printf("[agcdriver] buffer #%u%s: %u IB(s), done after %" PRIu64 " us\n", j->serial,
		       part_name(t, nth), n, (now_ns() - t0) / 1000u);
	else if (j->serial % 64u == 0 && !nth)  /* a heartbeat: the title's buffers after the logged ones; t=
						 * CLOCK_MONOTONIC, the clock of /proc/uptime with no suspend:
						 * it places the log's lines in time beside a board sampler */
		printf("[agcdriver] buffer #%u done (%u dwords, %u cut(s), %u IB(s), %" PRIu64 " us) t=%.2f\n", j->serial,
		       j->dw, j->ncuts, n, (now_ns() - t0) / 1000u, (double)now_ns() / 1e9);
	return part_ns;
}

/* a graphics buffer: its parts in order (one, the whole buffer, without a wait carried on the CPU) */
static void run_job(struct subq *sq, const struct job *j)
{
	struct part t = { .hold = -1 };
	uint64_t gpu_ns = 0;
	bool known = true;
	for (unsigned nth = 0; next_part(j, &t); nth++) {
		if (!t.empty || (!nth && t.hold < 0)) {
			int64_t ns = gfx_part(sq, j, &t, nth);
			known &= ns >= 0;
			gpu_ns += ns >= 0 ? (uint64_t)ns : 0;
		} else if (t.hold >= 0) {
			bool pending = false;
			hold_poll(sq, j, (unsigned)t.hold, 0, &pending, 0);
		}
	}
	/*
	 * The end of the submission (research/libSceAgcDriver-spec/end-of-submission.md): queue 0's
	 * graphics-core event once per buffer, after its last part. Every part's
	 * fence was reached above (gfx_part waits for it, or hold_poll took it), and the kernel's fence
	 * is an end-of-pipe release with the GL2 write-back behind every packet of the ring
	 * (gfx_v10_0.c gfx_v10_0_ring_emit_fence), so the title's own last write (title E: a
	 * WRITE_DATA to its label) is visible to the CPU before the event wakes a waiter. An inference
	 * from title E's renderer (it waits with no timeout for an event it never asks for); no source
	 * documents it. Raised also when the buffer's own releases raised events (the console's
	 * driver retires every submission). Context 0: the system's release carries no title context
	 * (not established; title E does not read it). If a title release's event is still pending
	 * (no wait took it yet) the end event leaves its data alone (ariel_agc_eos_event), so the
	 * title's context is the one the wait reports; what the console does then is not
	 * established. Compute queues unchanged (no source, no title waiting so).
	 */
#if AGC_EOS_MUTATION != 1               /* control (make check): the end-of-submission event left out */
	ariel_agc_eos_event(0);
#endif
	place_add(j, gpu_ns, known);
}

/*
 * A compute buffer (sdk/PROPOSAL-compute-queue/proposal.md, Concretely 4): one submission on its queue of the
 * compute preamble, the title's runs and a mark after each interrupt release; each mark's label in
 * order raises that queue's event (agc_driver.c), then the fence. A cut or the fence not reached in
 * 2 s stops the run naming the queue and the buffer's waits (3A; the console waits without a limit).
 * The walk let no flip, rendering wait or trace through: an interrupt release is the only cut on the
 * GPU. A wait on memory in the buffer's opening (W-A, above) makes one such submission of the part
 * before it and one of the part after it, the wait carried out on the CPU between them; a part of more
 * IBs than one job takes goes on in further ones ("A job past the kernel's IB limit").
 */
static void cq_part(struct subq *sq, const struct job *j, const struct part *t, unsigned nth, struct cq_regs *regs)
{
	const struct agc_gpu_ops *g = ariel_agc_gpu();
	struct agc_ib ibs[AGC_MAX_CQ_IBS];     /* next_part ends the part before it holds more */
	struct cq_saved saved[AGC_MAX_CQ_IBS / 2];      /* a run and its save */
	unsigned n = 0, nsaved = 0;
	int r = g->cq_preamble(j->queue, &ibs[n++]);
	if (r)
		job_stop(j, "the system's compute preamble could not be made", r);
	if (t->resumed) {
		uint32_t w[CQ_REG_DW];
		const unsigned dw = cq_registers(j, regs, w);
		if (dw && AGC_CUTS_MUTATION != 1 && (r = g->cmd_ib(j->queue, w, dw, &ibs[n++])))
			job_stop(j, "the IB of the buffer's registers could not be made", r);
	}
	const uint32_t value = part_value(sq, j);
	for (unsigned p = t->p0; p < t->p1; p++) {
		const struct piece *pc = &j->pieces[p];
		if (pc->dw && j->save && p >= j->save_from && !t->last) {    /* another job may follow with this run's registers */
			save_run(j, p, !nsaved, &saved[nsaved], &ibs[n]);
			n++, nsaved++;
		}
		if (pc->dw)
			ibs[n++] = (struct agc_ib){ pc->va, pc->dw };
		if (pc->cut >= 0 && pc->cut != t->hold &&
		    (r = g->cq_mark(j->queue, slot_of(t, (unsigned)pc->cut), value, &ibs[n++])))
			job_stop(j, "a mark could not be made", r);
	}
	uint64_t seq = 0, t0 = now_ns(), last = t0;
	if (__builtin_expect(g_nop_work, false)) {
		nop_work_scan(j, t);
		nop_work_same(j, t);
	}
	final_gate(sq);                 /* fix B: nothing more to the kernel once the exit waits for it */
	if ((r = g->cq_submit(j->queue, ibs, n, &seq))) {
		__atomic_store_n(&sq->submitting, 0u, __ATOMIC_RELEASE);    /* fix B: nothing in flight */
		job_stop(j, submit_refused(r), r);
	}
	fence_set(sq, j, seq);          /* fix A: a stop on this worker waits for it (settle_stop) */
	for (unsigned k = t->k0; k < t->k1; k++) {
		while (g->cq_label(j->queue, slot_of(t, k)) != value) {
			if (now_ns() - last > CUT_TIMEOUT_NS) {
				printf("[agcdriver] queue %#x buffer #%u: cut %u of %u (dword %u) not reached in 2 s\n", j->queue,
				       j->serial, k, j->ncuts, j->cuts[k].end);
				print_waits(j);
				ariel_agc_stop_dump(j->queue, j->serial, "a cut not reached in 2 s");  /* before the teardown */
				job_stop(j, "the GPU did not reach a cut in 2 s (its waits above); look at the kernel's messages",
					 k);
			}
			struct timespec ts = { 0, 50000 };
			nanosleep(&ts, NULL);
		}
		last = now_ns();
		ariel_agc_eop_interrupt(j->queue, j->cuts[k].context);
		if (j->serial <= LOGGED)
			printf("[agcdriver] queue %#x buffer #%u: cut %u (interrupt) reached after %" PRIu64 " us\n", j->queue,
			       j->serial, k, (last - t0) / 1000u);
	}
	bool pending = true;
	if (t->hold >= 0)               /* W-A: the wait after this job, its fence taken meanwhile */
		hold_poll(sq, j, (unsigned)t->hold, seq, &pending, last);
	r = pending ? g->cq_wait(j->queue, seq, CUT_TIMEOUT_NS) : 0;
	if (r == 1)
		fence_stop(j, r);
	if (r)
		fence_failed(j, r);
	__atomic_store_n(&sq->seq_seen, seq, __ATOMIC_RELEASE);    /* fix B: no exit waits for it */
	for (unsigned k = 0; k < nsaved; k++)   /* the job's fence wrote the GL2 back: the copies are whole */
		cq_regs_add(regs, j, &saved[k]);
	cq_time_add(j->queue, now_ns() - t0);
	if (j->serial <= LOGGED)
		printf("[agcdriver] queue %#x buffer #%u%s: %u IB(s), done after %" PRIu64 " us\n", j->queue, j->serial,
		       part_name(t, nth), n, (now_ns() - t0) / 1000u);
	else if (j->serial % 64u == 0 && !nth)
		printf("[agcdriver] queue %#x buffer #%u done (%u dwords, %u cut(s), %" PRIu64 " us)\n", j->queue,
		       j->serial, j->dw, j->ncuts, (now_ns() - t0) / 1000u);
}

/* a compute buffer: its parts in order, then the values its COPY_DATAs wrote (the first buffers) */
static void run_cjob(struct subq *sq, struct job *j)
{
	struct part t = { .hold = -1 };
	struct cq_regs regs;
	struct piece *split = NULL;
	bool more = false;
	while (!more && next_part(j, &t))
		more = t.resumed;
	if (more) {                     /* more than one job without a wait between: the runs as they are saved. The
					 * queue's own slot keeps the walk's (the same dwords) */
		if (!(split = save_points(j, &j->npieces, &j->save_from)))
			job_stop(j, "no memory for the table of the buffer's runs", j->npieces);
		j->pieces = split;
		j->save = true;
		memset(&regs, 0, sizeof regs);
	}
	t = (struct part){ .hold = -1 };
	for (unsigned nth = 0; next_part(j, &t); nth++) {
		if (!t.empty || (!nth && t.hold < 0))
			cq_part(sq, j, &t, nth, &regs);
		else if (t.hold >= 0) {
			bool pending = false;
			hold_poll(sq, j, (unsigned)t.hold, 0, &pending, 0);
		}
	}
	if (j->serial <= AGC_COPIES_LOGGED)
		print_copies(j);
	free(split);
}

/*
 * W4-a: the waits carried on the CPU and left on the GPU so far, and every queue's state (buffers
 * pending, the first one's: held at a wait carried on the CPU, being carried out or not started;
 * the last handed over and finished; title threads blocked handing over a ninth buffer). For the
 * run's summary and any stop: the queues' lock is taken if it comes free within 10 ms (a stop may
 * come from a thread that holds it), else the state is read as it stands.
 */
void ariel_agc_submit_report_queues(void)
{
	bool locked = false;
	for (int i = 0; i < 100 && !(locked = !pthread_mutex_trylock(&g_qlock)); i++) {
		struct timespec ts = { 0, 100000 };
		nanosleep(&ts, NULL);
	}
	printf("[waits] waits on memory in a buffer's opening carried out on the CPU (amendment 2, W-A): %u, %u of them "
	       "held (not holding when first read); left on the GPU: %u after state, %u on a "
	       "register, %u predicated\n", __atomic_load_n(&g_cpu_waits_run, __ATOMIC_RELAXED),
	       __atomic_load_n(&g_holds, __ATOMIC_RELAXED), g_gpu_waits_run[GW_AFTER_STATE],
	       g_gpu_waits_run[GW_REGISTER], g_gpu_waits_run[GW_PREDICATED]);
	printf("[waits] GL2 write-back jobs handed over while a wait carried on the CPU missed (amendment 3): %u; holds "
	       "that ended after one: %u; hand-overs or fence reads that failed: %u; the longest hand-over %.3f ms, "
	       "fence look %.3f ms; write-backs %s\n",
	       __atomic_load_n(&g_wbs, __ATOMIC_RELAXED), __atomic_load_n(&g_wb_holds, __ATOMIC_RELAXED),
	       __atomic_load_n(&g_wb_failed, __ATOMIC_RELAXED), __atomic_load_n(&g_wb_give_max, __ATOMIC_RELAXED) / 1e6,
	       __atomic_load_n(&g_wb_look_max, __ATOMIC_RELAXED) / 1e6, wb_vm_name());
	char who[32];
	for (unsigned q = 0; q <= AGC_CQ_END - AGC_CQ_FIRST; q++) {
		const struct subq *sq = q ? &g_cq[q - 1] : &g_gfx;
		if (!sq->up)
			continue;
		char state[896] = "no buffer pending";
		if (sq->n) {
			const struct job *h = &sq->q[sq->head];
			int l = snprintf(state, sizeof state, "%u buffer(s) pending, the first #%u ", sq->n, h->serial);
			if (sq->held) {
				char wbs[384], rd[AGC_NOW_LEN];
				wb_state(sq, now_ns(), wbs, sizeof wbs);
				snprintf(state + l, sizeof state - l, "HELD %.1f s at its wait at dword %u on %#" PRIx64
					 " (function %u, reference %#" PRIx64 ", mask %#" PRIx64 ", reads %s), nothing "
					 "of it on the GPU%s", (now_ns() - sq->hold_t0) / 1e9, sq->hold.at, sq->hold.va,
					 sq->hold.func, sq->hold.ref, sq->hold.mask,
					 now_of(sq->hold.va, sq->hold.wide ? 8u : 4u, rd, sizeof rd), wbs);
			} else
				snprintf(state + l, sizeof state - l, "%s", sq->busy ? "being carried out" : "not started");
		}
		printf("[waits] %s: %s; last handed over #%u, last finished #%u; %u title thread(s) blocked handing over "
		       "(a queue takes %d)\n", queue_name(sq->queue, who, sizeof who), state, sq->serial, sq->done,
		       sq->submitters, QUEUE_LEN);
	}
	if (locked)
		pthread_mutex_unlock(&g_qlock);
}

static const char *const write_kind[] = { "WRITE_DATA", "RELEASE_MEM", "COPY_DATA", "COND_WRITE", "ATOMIC_MEM" };

/*
 * The cache path of a write the walk keeps (the stop's report; amendment 3, "Run screen2" and "To
 * decide" 1): which path a title's label write takes decides whether the CPU sees it before the
 * GL2 is written back.
 * - WRITE_DATA dword 1: DST_SEL [11:8] (0 a register, 1 memory synced across GRBM, 2 TC_L2, 3 GDS,
 *   5 memory), WR_CONFIRM [20], CACHE_POLICY [26:25] (0 LRU, 1 STREAM, 2 NOA, 3 BYPASS), ENGINE_SEL
 *   [31:30] (0 the ME, 1 the PFP). Mesa 26.2.6 src/amd/common/sid.h:84-86 (WRITE_DATA_DST_SEL,
 *   _WR_CONFIRM, _CACHE_POLICY); the values and ENGINE_SEL: build/src/amd/common/
 *   amd_cp_packets_gfx11.h:1833-1860 (the PFP's WRITE_DATA word 1; the gfx11 table, its field
 *   positions the same as sid.h's). DST_SEL 1: build/src/amd/common/amdgfxregs.h:400
 *   (V_371_MEM_GRBM of R_371_WRITE_DATA_CONTROL, a table tagged "<= gfx6") and sid.h:108
 *   (COPY_DATA_DST_MEM_GRBM 1, "sync across GRBM, deprecated"); its use on gfx10 not checked.
 * - RELEASE_MEM dword 1: EVENT_TYPE [5:0], EVENT_INDEX [11:8], GCR_CNTL [24:12] (its width:
 *   amd_cp_packets_gfx11.h:2797, S_491_GCR_CNTL), its bits named on gfx10: GLM_WB 12, GLM_INV 13,
 *   GLV_INV 14, GL1_INV 15, GL2_INV 20, GL2_WB 21, SEQ 22 (Linux v6.18 nvd.h, as
 *   sdk/include/ariel/cmdbuf.h RELEASE_MEM_GCR_*), any other GCR bit given raw ("other");
 *   CACHE_POLICY [26:25] (cmdbuf.h RELEASE_MEM_CACHE_POLICY; the values as WRITE_DATA's,
 *   amd_cp_packets_gfx11.h:2800-2806). Dword 2: DST_SEL [17:16] (0 the memory controller, 1 TC_L2;
 *   amd_cp_packets_gfx11.h:2819-2823, cmdbuf.h RELEASE_MEM_DST_SEL), INT_SEL [26:24] (cmdbuf.h).
 */
void ariel_agc_write_path(const struct agc_write *w, char *buf, size_t n)
{
	static const char *const policy[] = { "LRU", "STREAM", "NOA", "BYPASS" };
	buf[0] = 0;
	if (w->kind == AGC_W_WRITE_DATA) {
		static const char *const dst[] = { "register", "memory sync across GRBM", "TC_L2", "GDS", "?", "memory" };
		const uint32_t c = w->ctl[0], d = (c >> 8) & 0xfu, e = c >> 30;
		snprintf(buf, n, "dst_sel %u %s, engine %u %s, cache policy %u %s, %s", d, d < 6u ? dst[d] : "?", e,
			 e == 0u ? "ME" : e == 1u ? "PFP" : "?", (c >> 25) & 3u, policy[(c >> 25) & 3u],
			 (c >> 20) & 1u ? "write confirm" : "no write confirm");
	} else if (w->kind == AGC_W_RELEASE_MEM) {
		static const struct { unsigned bit; const char *name; } gcr[] = {
			{ 12, "GLM_WB" }, { 13, "GLM_INV" }, { 14, "GLV_INV" }, { 15, "GL1_INV" },
			{ 20, "GL2_INV" }, { 21, "GL2_WB" }, { 22, "SEQ" } };
		const uint32_t c = w->ctl[0], c2 = w->ctl[1], d = (c2 >> 16) & 3u;
		int l = snprintf(buf, n, "event %#x index %u, GCR %#x", c & 0x3fu, (c >> 8) & 0xfu, (c >> 12) & 0x1fffu);
		uint32_t rest = c & 0x01fff000u;
		for (unsigned k = 0; k < sizeof gcr / sizeof gcr[0]; k++)
			if (c >> gcr[k].bit & 1u) {
				rest &= ~(1u << gcr[k].bit);
				if (l >= 0 && (size_t)l < n)
					l += snprintf(buf + l, n - (size_t)l, " %s", gcr[k].name);
			}
		if (rest && l >= 0 && (size_t)l < n)
			l += snprintf(buf + l, n - (size_t)l, " other %#x", rest >> 12);
		if (l >= 0 && (size_t)l < n)
			snprintf(buf + l, n - (size_t)l, ", cache policy %u %s, dst_sel %u %s, int_sel %u", (c >> 25) & 3u,
				 policy[(c >> 25) & 3u], d, d == 0u ? "memory controller" : d == 1u ? "TC_L2" : "?",
				 (c2 >> 24) & 7u);
	}
}

/* one pending buffer: its waits (those of its opening carried on the CPU, then those left on the
 * GPU) and the locations it writes, each with the value there now */
static void report_job(const struct job *j, const char *who, const char *state, bool locked)
{
	char now[AGC_NOW_LEN], opening[24] = "unknown";
	const bool read = locked || AGC_CUTS_MUTATION == 6;
	const unsigned ncuts = read ? j->ncuts : 0u;    /* the table is the worker's to free under the lock */
	unsigned holds = 0;
	for (unsigned k = 0; k < ncuts; k++)
		holds += j->cuts[k].hold;
	if (read)
		snprintf(opening, sizeof opening, "%u", holds);
	printf("[pending] %s buffer #%u (%u dwords at %#" PRIx64 "), %s: %s wait(s) at its opening on the CPU%s, %u "
	       "left on the GPU; %u location(s) written%s, %u timestamp(s)\n", who, j->serial, j->dw, j->va, state, opening,
	       read ? "" : " (the queues' lock did not come free: its table not read)", j->memwaits, j->writes,
	       j->writes_lost ? " (more not kept)" : "", j->stamps);
	for (unsigned k = 0; k < ncuts; k++) {
		const struct agc_memwait *w = &j->cuts[k].mw;
		if (j->cuts[k].hold)
			printf("[pending]   #%u opening wait at dword %u on %#" PRIx64 " (now %s): function %u, "
			       "reference %#" PRIx64 ", mask %#" PRIx64 "\n", j->serial, w->at, w->va,
			       now_of(w->va, w->wide ? 8u : 4u, now, sizeof now), w->func, w->ref, w->mask);
	}
	for (unsigned k = 0; k < j->memwaits && k < AGC_MAX_WAITS; k++) {
		const struct agc_memwait *w = &j->wait[k];
		printf("[pending]   #%u wait at dword %u on %#" PRIx64 " (now %s): function %u, reference %#"
		       PRIx64 ", mask %#" PRIx64 "\n", j->serial, w->at, w->va, now_of(w->va, w->wide ? 8u : 4u, now, sizeof now),
		       w->func, w->ref, w->mask);
	}
	if (j->memwaits > AGC_MAX_WAITS)
		printf("[pending]   #%u: %u more wait(s) not kept\n", j->serial, j->memwaits - AGC_MAX_WAITS);
	for (unsigned k = 0; k < j->writes; k++) {
		const struct agc_write *w = &j->write[k];
		now_of(w->va, w->bytes == 8u ? 8u : 4u, now, sizeof now);
		char val[64];
		if (!w->value_known)
			snprintf(val, sizeof val, "a value read from memory");
		else if (w->kind == AGC_W_ATOMIC_MEM)
			snprintf(val, sizeof val, "operation %u, source %#" PRIx64, w->op, w->value);
		else if (w->kind == AGC_W_COND_WRITE)
			snprintf(val, sizeof val, "%#" PRIx64 " if its compare holds", w->value);
		else
			snprintf(val, sizeof val, "%#" PRIx64, w->value);
		char path[200], said[208] = "";
		ariel_agc_write_path(w, path, sizeof path);
		if (path[0])
			snprintf(said, sizeof said, " [%s]", path);
		printf("[pending]   #%u writes %#" PRIx64 " (now %s, %u bytes): last by %s at dword %u%s, %s; "
		       "%u write(s) there\n", j->serial, w->va, now, w->bytes, write_kind[w->kind], w->at, said, val,
		       w->count);
	}
	if (j->writes_lost)
		printf("[pending]   #%u: %u write(s) to other locations not kept (at most %d)\n", j->serial,
		       j->writes_lost, AGC_MAX_WRITES);
}

/*
 * At a stop: every buffer still pending on every queue (the one being carried out, held at a wait
 * carried on the CPU, or not started, and those queued behind it), its waits and what it would
 * write, so a wait nobody ends shows whether its writer is queued, and behind what. The memory is
 * read as print_waits reads it (the title's mappings as they stand; a location unmapped since the
 * walk is not checked). The queues' lock as in ariel_agc_submit_report_queues; without it the buffers'
 * tables of cuts, which the worker frees under it, are not read, and the line says so.
 */
#define PENDING_SHOWN 32         /* buffers shown at one stop: about 60 lines each at most */
void ariel_agc_submit_report_pending(void)
{
	bool locked = false;
	for (int i = 0; i < 100 && !(locked = !pthread_mutex_trylock(&g_qlock)); i++) {
		struct timespec ts = { 0, 100000 };
		nanosleep(&ts, NULL);
	}
	char who[32];
	unsigned shown = 0, left = 0;
	for (unsigned q = 0; q <= AGC_CQ_END - AGC_CQ_FIRST; q++) {
		const struct subq *sq = q ? &g_cq[q - 1] : &g_gfx;
		if (!sq->up || !sq->n)
			continue;
		queue_name(sq->queue, who, sizeof who);
		for (unsigned k = 0; k < sq->n && k < QUEUE_LEN; k++) {
			if (shown == PENDING_SHOWN) {
				left++;
				continue;
			}
			shown++;
			const char *state = k ? "queued behind it" : sq->held ? "the first, HELD at a wait on the CPU" :
					    sq->busy ? "the first, being carried out" : "the first, not started";
			report_job(&sq->q[(sq->head + k) % QUEUE_LEN], who, state, locked);
		}
	}
	if (left)
		printf("[pending] %u more pending buffer(s) not shown (at most %d)\n", left, PENDING_SHOWN);
	if (locked)
		pthread_mutex_unlock(&g_qlock);
}

/* the same buffers in the same order, copied for the stop dump (agc_dump.c ariel_agc_stop_dump); without
 * the lock, of the waits carried on the CPU only the one held now (kept in the queue itself) */
unsigned ariel_agc_submit_pending_list(struct agc_pending_buf *out, unsigned max)
{
	bool locked = false;
	for (int i = 0; i < 100 && !(locked = !pthread_mutex_trylock(&g_qlock)); i++) {
		struct timespec ts = { 0, 100000 };
		nanosleep(&ts, NULL);
	}
	unsigned all = 0;
	for (unsigned q = 0; q <= AGC_CQ_END - AGC_CQ_FIRST; q++) {
		const struct subq *sq = q ? &g_cq[q - 1] : &g_gfx;
		if (!sq->up || !sq->n)
			continue;
		for (unsigned k = 0; k < sq->n && k < QUEUE_LEN; k++, all++) {
			if (all >= max)
				continue;
			const struct job *j = &sq->q[(sq->head + k) % QUEUE_LEN];
			struct agc_pending_buf *b = &out[all];
			memset(b, 0, sizeof *b);
			b->queue = j->queue, b->serial = j->serial, b->dw = j->dw, b->va = j->va;
			b->state = k ? "queued behind it" : sq->held ? "the first, HELD at a wait on the CPU" :
				   sq->busy ? "the first, being carried out" : "the first, not started";
			if (!locked && !k && sq->held) {
				b->opening[b->nwaits] = true;
				b->wait[b->nwaits++] = sq->hold;
			}
			for (unsigned c = 0; locked && c < j->ncuts && b->nwaits < AGC_PENDING_HOLDS; c++)
				if (j->cuts[c].hold) {
					b->opening[b->nwaits] = true;
					b->wait[b->nwaits++] = j->cuts[c].mw;
				}
			for (unsigned w = 0; w < j->memwaits && w < AGC_MAX_WAITS; w++)
				b->wait[b->nwaits++] = j->wait[w];
			b->gpu_waits = j->memwaits;
			b->writes = j->writes < AGC_MAX_WRITES ? j->writes : AGC_MAX_WRITES;
			b->writes_lost = j->writes_lost;
			memcpy(b->write, j->write, b->writes * sizeof b->write[0]);
		}
	}
	if (locked)
		pthread_mutex_unlock(&g_qlock);
	return all;
}

/* the title's graphics command buffers submitted so far (ariel-run --run-for's summary) */
unsigned ariel_agc_submit_buffers(void)
{
	pthread_mutex_lock(&g_qlock);
	unsigned n = g_gfx.serial;
	pthread_mutex_unlock(&g_qlock);
	return n;
}

static void *worker(void *arg)
{
	struct subq *sq = arg;
	/* the queue this thread carries out, found by its thread id (a stop raised on a worker cannot
	 * wait for its own queue: ariel_agc_submit_settle_stop); gettid is a system call, async-signal
	 * safe; published with release, read with acquire */
	__atomic_store_n(&sq->tid, (pid_t)syscall(SYS_gettid), __ATOMIC_RELEASE);
	pthread_mutex_lock(&g_qlock);
	for (;;) {
		while (!sq->n)
			pthread_cond_wait(&g_qcv, &g_qlock);
		struct job j = sq->q[sq->head];
		sq->busy = true;
		sq->next_hold = 0;
		pthread_mutex_unlock(&g_qlock);
		if (j.queue)
			run_cjob(sq, &j);
		else
			run_job(sq, &j);
		pthread_mutex_lock(&g_qlock);
		/* the job's tessellated-draw list goes back to the table. Its slot is cleared too, only as a
		 * guard: nothing reads a slot's tess_list today (report_job does not, print_tess gets the
		 * worker's own copy), but a future reader of the queue would otherwise see a list another
		 * buffer may have taken */
		sq->q[sq->head].tess_list = 0;
#if AGC_TESS_MUTATION != 3      /* control (make check): the list never given back */
		tess_list_put(j.tess_list);
#endif
		free(j.accepted);       /* under the lock: writes_commands reads the queued ones */
		struct job *slot = &sq->q[sq->head];
		slot->ncuts = slot->npieces = 0;        /* a stop's report reads the tables under the lock only */
		if (slot->cuts != slot->cut_small)
			free(slot->cuts);
		if (slot->pieces != slot->piece_small)
			free(slot->pieces);
		slot->cuts = NULL, slot->pieces = NULL;
		sq->head = (sq->head + 1) % QUEUE_LEN;
		sq->n--;
		sq->busy = false;
		/* atomic: a stop reads it before it may take the lock (ariel_agc_submit_settle_stop) */
		__atomic_store_n(&sq->done, j.serial, __ATOMIC_RELAXED);
		pthread_cond_broadcast(&g_qcv);
		/* a removed flexible mapping's pages waiting for this buffer may go now (kernel_direct.c,
		 * the quarantine); without the queues' lock (the memory lock comes first) and without
		 * waiting for the memory lock */
		pthread_mutex_unlock(&g_qlock);
		ariel_direct_quarantine_drain();
		pthread_mutex_lock(&g_qlock);
	}
	return NULL;
}

/* queues a walked buffer on its queue (waits while that queue is full); its serial. The census's heap
 * tables become the job's */
static uint32_t enqueue(uint64_t va, uint32_t dw, struct census *c)
{
	struct subq *sq = subq_of(c->queue);
	pthread_mutex_lock(&g_qlock);
	if (!sq->up) {
		pthread_t t;
		sq->queue = c->queue;
		if (pthread_create(&t, NULL, worker, sq)) {
			pthread_mutex_unlock(&g_qlock);
			ariel_stop(c->queue ? "sceAgcDriverSubmitAcb: the queue's submission worker cannot be started\n"
					    : "sceAgcDriverSubmitDcb: the submission worker cannot be started\n");
		}
		pthread_detach(t);
		sq->up = true;
	}
	sq->submitters++;
	while (sq->n == QUEUE_LEN || g_closing)
		pthread_cond_wait(&g_qcv, &g_qlock);
	sq->submitters--;
	struct job *j = &sq->q[(sq->head + sq->n) % QUEUE_LEN];
	j->va = va;
	j->dw = dw;
	j->queue = c->queue;
	j->serial = ++sq->serial;
	j->ncuts = c->ncuts;
	j->cuts = c->cut_heap ? c->cut_heap : memcpy(j->cut_small, c->cut_small, c->ncuts * sizeof j->cuts[0]);
	c->cut_heap = NULL;
	j->memwaits = c->memwaits;
	memcpy(j->wait, c->wait, sizeof j->wait);
	j->copies = c->copies;
	memcpy(j->copy, c->copy, sizeof j->copy);
	j->writes = c->writes;
	j->writes_lost = c->writes_lost;
	j->stamps = c->stamps;
	memcpy(j->write, c->write, sizeof j->write);
	j->save = false;
	j->npieces = c->npieces;
	j->pieces = c->piece_heap ? c->piece_heap : memcpy(j->piece_small, c->piece_small,
							   c->npieces * sizeof j->pieces[0]);
	c->piece_heap = NULL;
	j->ntess = c->ntess;
	j->tess_list = c->tess_list;    /* the job holds the walk's list now */
	j->njumps = c->njumps;          /* 0 on a compute queue */
	memcpy(j->jump, c->jump, sizeof j->jump[0] * (c->njumps < AGC_MAX_JUMPS ? c->njumps : AGC_MAX_JUMPS));
	j->accepted = c->accepted;
	sq->n++;
	uint32_t s = j->serial;
	pthread_cond_broadcast(&g_qcv);
	pthread_mutex_unlock(&g_qlock);
	return s;
}

/* the buffers queued on every queue, the one being carried out included (a queue's n drops after
 * it); g_qlock held */
static unsigned queued_locked(void)
{
	unsigned left = g_gfx.n;
	for (unsigned q = 0; q < AGC_CQ_END - AGC_CQ_FIRST; q++)
		left += g_cq[q].n;
	return left;
}

/* for the tests: wait until every queued buffer of every queue has been carried out */
void ariel_agc_submit_drain(void)
{
	pthread_mutex_lock(&g_qlock);
	while (queued_locked())
		pthread_cond_wait(&g_qcv, &g_qlock);
	pthread_mutex_unlock(&g_qlock);
}

/*
 * The early end of a settle. With the queues closed, a buffer held on the CPU can wait for a label that
 * only a buffer not accepted any more would write (title I: compute 0x3d handed over before its
 * frame's graphics); no GPU work then ends the hold (a CPU thread of the title still can: its buffer
 * is dropped all the same, with nothing on a ring). The settle ends when, under g_qlock, all of this
 * holds and stays:
 * - no submission is being handed over and every one made was seen signaled by its worker
 *   (submitting, last_seq / seq_seen; the stopping worker's own queue too): no title job on a ring.
 *   A buffer cut at its wait is held only once its earlier part's fence signaled (hold_poll);
 * - the first buffer of every other non-empty queue is held (being taken, carried out or not started:
 *   not held);
 * - the same holds see HELD_WBS more GL2 write-backs done. The first may have been handed over before
 *   the look that found this state, the second was after it, and the worker looks at the label again
 *   before it sees the third done. Write-backs refused, failed or absent count nothing: the bound.
 * g_final is set under the same lock: a held worker takes the lock before it hands a job over, so no
 * title job reaches the kernel after this look. A write-back may still be on a ring: settle_kernel
 * waits for it. line: the held buffers.
 */
#if AGC_HELD_MUTATION == 7      /* control (test_agc_submit_m66): one write-back too few */
#define HELD_WBS 2u
#else
#define HELD_WBS 3u
#endif
struct settle_look {
	bool on;
	uint64_t t0[AGC_QUEUES];        /* the hold's start (0: nothing held) */
	unsigned wb[AGC_QUEUES];
};

static bool settle_held(struct settle_look *s, const struct subq *own, char *line, size_t n)
{
#if AGC_HELD_MUTATION == 1      /* control (test_agc_submit_m60): no early end */
	return false;
#endif
	bool same = s->on, any = false;
	s->on = false;
	for (unsigned q = 0; q < AGC_QUEUES; q++) {
		const struct subq *sq = q ? &g_cq[q - 1] : &g_gfx;
		uint64_t t0 = 0;
#if AGC_HELD_MUTATION != 2      /* control (test_agc_submit_m61): the jobs in flight ignored */
		if (__atomic_load_n(&sq->submitting, __ATOMIC_SEQ_CST) ||
		    (__atomic_load_n(&sq->seq_set, __ATOMIC_ACQUIRE) &&
		     __atomic_load_n(&sq->last_seq, __ATOMIC_RELAXED) != __atomic_load_n(&sq->seq_seen, __ATOMIC_ACQUIRE)))
			return false;
		if (sq != own && sq->n && !sq->held)
			return false;
#endif
		if (sq != own && sq->n && sq->held)
			t0 = sq->hold_t0, any = true;
		same &= s->t0[q] == t0;
		s->t0[q] = t0;
	}
	if (!any)
		return false;
	s->on = true;
	for (unsigned q = 0; !same && q < AGC_QUEUES; q++)
		s->wb[q] = __atomic_load_n(q ? &g_cq[q - 1].wb_seen : &g_gfx.wb_seen, __ATOMIC_RELAXED);
#if AGC_HELD_MUTATION != 3      /* control (test_agc_submit_m62): ends on the first look */
	if (!same)
		return false;
	for (unsigned q = 0; q < AGC_QUEUES; q++)
		if (s->t0[q] && __atomic_load_n(q ? &g_cq[q - 1].wb_seen : &g_gfx.wb_seen, __ATOMIC_RELAXED) - s->wb[q] <
		    HELD_WBS)
			return false;
#endif
	__atomic_store_n(&g_final, 1u, __ATOMIC_SEQ_CST);
	size_t l = (size_t)snprintf(line, n, "[settle] held buffer(s) that no GPU work left can release, not waited for:");
	for (unsigned q = 0; q < AGC_QUEUES && l < n; q++) {
		const struct subq *sq = q ? &g_cq[q - 1] : &g_gfx;
		char who[32], now[AGC_NOW_LEN];
		if (!s->t0[q])
			continue;
		if (n - l < 200u) {
			l += (size_t)snprintf(line + l, n - l, " more;");
			break;
		}
		l += (size_t)snprintf(line + l, n - l, " %s #%u on %#" PRIx64 " (reads %s);",
				      queue_name(sq->queue, who, sizeof who), sq->q[sq->head].serial, sq->hold.va,
				      now_of(sq->hold.va, sq->hold.wide ? 8u : 4u, now, sizeof now));
	}
	if (l < n)
		snprintf(line + l, n - l, " no job of the title on a ring\n");
	return true;
}

/* closes the queues, then waits up to timeout_ns for the queued buffers, or until no GPU work left
 * can release them (settle_held; line, else ""); the buffers left */
static unsigned wait_queue(uint64_t timeout_ns, char *line, size_t n)
{
	uint64_t t0 = now_ns();
	struct settle_look look = { 0 };
	line[0] = 0;
	pthread_mutex_lock(&g_qlock);
	g_closing = true;
	pthread_mutex_unlock(&g_qlock);
	for (;;) {
		pthread_mutex_lock(&g_qlock);
		unsigned left = queued_locked();
		bool end = left && settle_held(&look, NULL, line, n);
		pthread_mutex_unlock(&g_qlock);
		if (!left || end || now_ns() - t0 > timeout_ns)
			return left;
		struct timespec ts = { 0, 1000000 };
		nanosleep(&ts, NULL);
	}
}

/*
 * Fix B (research/teardown-freeze.md, section 6 B; built 2026-12-08 after title D's run tess3): an exit
 * whose settle ends with a job of the title still unsignaled on a ring keeps the process, and so its
 * render-node file, VM, contexts and memory, until the kernel has timed that job out and reset its
 * queue, then exits. Title D's tess3 (launcher-20261208-tess3.log 21598-21604): graphics #23557 hung on
 * the GPU between two of its own releases, the graphics worker stopped after 2 s ("did not reach a
 * cut"), the settle ended at its 3 s bound with the job still on the ring, the exit came, and the
 * board froze: the kernel's ring timeout then resets the queue with the VM already gone (H2; run 14's
 * faults), whereas run screen2's reset with the VM alive was survived.
 *
 * The kernel's job timeout on this board: amdgpu sets 10000 ms for gfx and compute alike unless
 * amdgpu.lockup_timeout says otherwise (Linux 6.18.62 amdgpu_device.c:4370-4371,
 * amdgpu_device_get_job_timeout_settings; amdgpu_drv.c:356-371, its DOC: "By default(with no
 * lockup_timeout settings), the timeout for all jobs is 10000"); the image sets no lockup_timeout
 * (os/kernel/arielos.fragment:57, CONFIG_CMDLINE, the whole command line: the kernel boots as
 * EFI/BOOT/BOOTX64.EFI with no boot loader to add arguments, os/br2-external/board/arielos/genimage.cfg).
 * The timer: armed when a job reaches the hardware and re-armed on each later one and each finished
 * one (drm/scheduler/sched_main.c:403-409 mod_delayed_work, :501-507 drm_sched_job_begin, :1140-1155);
 * at most 2 jobs per gfx or compute ring are on the hardware (amdgpu_sched_hw_submission = 2,
 * amdgpu_drv.c:178, amdgpu_ring.c:238), so with the hung job at a ring's head no job is pushed after
 * this wait starts unless that ring had a free slot: the kernel times it out at most 10 s after this
 * wait starts, when the hung job is the ring's head at the wait's start (a job ahead of it that
 * still runs then delays it: its own end restarts the timer). Then the queue reset
 * (gfx_v10_0.c:9518-9583, gfx_v10_0_reset_kgq; :9585 the compute one): KIQ ring tests, each bounded by
 * adev->usec_timeout (amdgpu.h:970) = AMDGPU_MAX_USEC_TIMEOUT 100 ms (amdgpu.h:283, set at
 * amdgpu_device.c:4508), and amdgpu_ring_reset_helper_end signals the guilty fence with -ETIME and the
 * same context's later ones with -ECANCELED (amdgpu_fence.c:805-807), then re-emits the other
 * contexts' commands and restarts the scheduler (amdgpu_ring.c:820-835): 100 ms more before the exit
 * when a fence ended with an error. A soft recovery would end the fence with -ENODATA
 * (amdgpu_ring.c:456-475; gfx_v10_0.c defines none for these rings, so not expected); a failed ring
 * reset marks the job -ETIME and runs a full GPU recovery (amdgpu_job.c:150-170), whose fences may
 * signal before the recovery has finished: the 100 ms only partly covers that case. The fence wait (DRM_AMDGPU_WAIT_CS, libdrm's
 * amdgpu_cs_query_fence_status, the backends' wait / cq_wait) returns a signaled fence's error
 * (amdgpu_cs.c:1553-1554), so the line says how each fence ended. The bound: 10 s + 2 s margin (the
 * reset's ring tests, the timer's jiffy and the TDR worker's scheduling, well under 1 s together;
 * 2 s keeps room), counted from the start of this wait, re-armed once when a fence ends with an error
 * while another stays open (chained hangs on one ring: every title compute queue is a context on
 * compute ring 0, and after the first reset the others' jobs are re-emitted and the timer restarts,
 * so a second hung job is timed out about 10 s later), then the exit regardless. Worst case: 24 s
 * of wait (+ 100 ms), 27 s from a stop with its 3 s settle. Not covered: a third hung job on one
 * ring, a ring whose slot was free and got another process's job after the wait began (its timer
 * re-armed once, the reset may come after the bound), a full GPU recovery slower than the margin
 * (not seen: run 14 and screen2 both "reset succeeded"), and exits Ariel cannot catch (SIGKILL: fix
 * D). And the wait's own cost: g_final holds back every later part, so a job of the title that waits
 * on the GPU for a part held back (a W-A split's next part, another queue's work) becomes a timeout
 * itself; that can only happen when something already was open at the settle's end.
 *
 * The fences: per queue the last submission (the worker's fence_set), unless its worker saw it
 * signaled (seq_seen) or the stopping worker's own wait answered it (own, own_fence); a GL2
 * write-back outstanding on a queue's own context (amendment 3; same context, so the later sequence
 * covers both) or on the system's VM (amendment 4, wb_done). First g_final is set (every caller
 * exits next; the workers hand nothing more to the kernel) and a submission already past final_gate
 * is waited for (submitting), so no job reaches the kernel after the list is made. Then one look, not
 * blocking (the fast path: every fence signaled, nothing written, the exit at once: normally no look
 * at all, the workers saw their fences). Else each fence still open is looked at every 1 ms (1 ms
 * waits) until all have signaled or the deadline passed. Async-signal use (the fault handler): only
 * atomic loads, clock_gettime, nanosleep and the backend's fence look (an ioctl on stack arguments,
 * no lock for a queue already up, agc_submit_gpu.c cq_up / wait); snprintf as the handler already
 * uses it. The fault handler waits like any stop: a second fault on the same thread inside the wait
 * (the signal blocked in its own handler) ends the process at once, as before fix B. The title's
 * other threads keep running meanwhile (at most the bound).
 *
 * line: "" when nothing was waited for, else one [settle] line: the wait, each fence that was open
 * (its queue, buffer, sequence, how it ended: 0 finished, -62 ETIME the kernel timed it out, -125
 * ECANCELED cancelled by its context's reset, another error, or still unsignaled at the bound), the
 * time. The fences still unsignaled at the bound.
 */
#define KERNEL_JOB_TIMEOUT_NS 10000000000ull    /* amdgpu_device.c:4370-4371, no lockup_timeout */
#define KERNEL_RESET_MARGIN_NS 2000000000ull
static uint64_t g_kernel_wait_ns = KERNEL_JOB_TIMEOUT_NS + KERNEL_RESET_MARGIN_NS;

void ariel_agc_submit_kernel_wait_bound(uint64_t ns)
{
	g_kernel_wait_ns = ns;
}

struct kfence {
	struct subq *sq;        /* NULL: a write-back on the system's VM */
	uint32_t queue, serial;
	uint64_t seq;
	int r;                  /* 1 open, 0 signaled, < 0 the fence's error (or the look's) */
	bool waited;            /* open at the first look */
	uint64_t ns;            /* when it was seen ending, from the wait's start */
};

static int kfence_look(const struct agc_gpu_ops *g, const struct kfence *f, uint64_t ns)
{
	if (!f->sq)
		return g->wb_done ? g->wb_done(AGC_WB_SYSTEM_VM, f->seq) : 0;
	return f->queue ? g->cq_wait(f->queue, f->seq, ns) : g->wait(f->seq, ns);
}

/* the fence a queue still has on the kernel: its last submission or a later write-back on its own
 * context; false when none (or its worker saw it signaled) */
static bool kfence_of(struct subq *sq, uint64_t *seq, uint32_t *serial)
{
	bool any = __atomic_load_n(&sq->seq_set, __ATOMIC_ACQUIRE);
	*seq = any ? __atomic_load_n(&sq->last_seq, __ATOMIC_RELAXED) : 0;
	*serial = __atomic_load_n(&sq->last_serial, __ATOMIC_RELAXED);
	if (__atomic_load_n(&sq->wb_out, __ATOMIC_ACQUIRE) &&
	    __atomic_load_n(&sq->wb_q, __ATOMIC_RELAXED) == sq->queue) {
		uint64_t w = __atomic_load_n(&sq->wb_seq, __ATOMIC_RELAXED);
		if (w > *seq) {
			*seq = w;
#if AGC_HELD_MUTATION != 6      /* control (test_agc_submit_m65): a write-back with no job before it missed */
			any = true;     /* also of a buffer held before its first job */
#endif
		}
	}
	return any && *seq != __atomic_load_n(&sq->seq_seen, __ATOMIC_ACQUIRE);
}

static __attribute__((unused)) unsigned settle_kernel(const struct subq *own, int own_fence, char *line, size_t n)
{
	if (n)
		line[0] = 0;
#if AGC_STOP_MUTATION == 5      /* control (test_agc_submit_m13): the exit does not wait for the kernel */
	(void)own;
	(void)own_fence;
	(void)kfence_look;
	(void)kfence_of;
	return 0;
#else
	const struct agc_gpu_ops *g = ariel_agc_gpu();
	const uint64_t t0 = now_ns(), bound = g_kernel_wait_ns;
	/* every caller exits next: from here no worker hands anything more to the kernel; a submission
	 * already past final_gate is waited for (at most the bound) so its fence is listed below */
	__atomic_store_n(&g_final, 1u, __ATOMIC_SEQ_CST);
	for (unsigned q = 0; q < AGC_QUEUES; q++) {
		struct subq *sq = q ? &g_cq[q - 1] : &g_gfx;
#if AGC_STOP_MUTATION == 6      /* control (test_agc_submit_m14): a submission in flight not waited for */
		break;
#endif
		while (sq != own && (__atomic_load_n(&sq->submitting, __ATOMIC_SEQ_CST) ||
#if AGC_HELD_MUTATION != 5      /* control (test_agc_submit_m64): a write-back being handed over not waited for */
				     __atomic_load_n(&sq->wb_giving, __ATOMIC_SEQ_CST) ||
#endif
				     0) && now_ns() - t0 < bound) {
			struct timespec ts = { 0, 100000 };
			nanosleep(&ts, NULL);
		}
	}
	struct kfence f[2 * AGC_QUEUES];
	unsigned nf = 0, open = 0;
	for (unsigned q = 0; q < AGC_QUEUES; q++) {
		struct subq *sq = q ? &g_cq[q - 1] : &g_gfx;
		uint64_t seq;
		uint32_t serial;
		/* the stopping worker's own last submission, already answered by its own wait: not again */
		if (kfence_of(sq, &seq, &serial) && !(sq == own && own_fence != 1 && own_fence != 2 &&
						      seq == __atomic_load_n(&sq->last_seq, __ATOMIC_RELAXED)))
			f[nf++] = (struct kfence){ sq, sq->queue, serial, seq, 1, false, 0 };
		if (__atomic_load_n(&sq->wb_out, __ATOMIC_ACQUIRE) &&
		    __atomic_load_n(&sq->wb_q, __ATOMIC_RELAXED) == AGC_WB_SYSTEM_VM)
			f[nf++] = (struct kfence){ NULL, sq->queue, 0, __atomic_load_n(&sq->wb_seq, __ATOMIC_RELAXED), 1, false,
						   0 };
	}
	for (unsigned i = 0; i < nf; i++)       /* the fast path: one look, not blocking */
		if ((f[i].r = kfence_look(g, &f[i], 1)) == 1)
			open++, f[i].waited = true;
#if AGC_STOP_MUTATION != 7      /* control (test_agc_submit_m15): the wait entered with nothing open */
	if (!open)
		return 0;
#endif
	/* the deadline: the bound from now; re-armed once (to the bound from that moment) when a fence
	 * ends with an error while another stays open: a second hung job on the same ring (every title
	 * compute queue is a context on compute ring 0) is timed out only after the first one's reset
	 * restarted that ring's timer. At most 2 x the bound in all */
	const uint64_t w0 = now_ns();
	uint64_t deadline = w0 + bound;
	bool rearmed = false, failed = false;
	for (;;) {
		open = 0;
		bool err = false;
		for (unsigned i = 0; i < nf; i++) {
			if (f[i].r != 1)
				continue;
			uint64_t seq;
			uint32_t serial;
			if (f[i].sq && kfence_of(f[i].sq, &seq, &serial) && seq > f[i].seq)
				f[i].seq = seq, f[i].serial = serial;   /* handed over after the first look */
			if ((f[i].r = kfence_look(g, &f[i], 1000000ull)) == 1)
				open++;
			else {
				f[i].ns = now_ns() - w0;
				err |= f[i].r < 0;
			}
		}
		failed |= err;
		const uint64_t now = now_ns();
#if AGC_STOP_MUTATION != 8      /* control (test_agc_submit_m16): the bound never re-armed */
		if (err && open && !rearmed) {
			deadline = now + bound;
			rearmed = true;
		}
#endif
		if (!open || now >= deadline)
			break;
		struct timespec ts = { 0, 1000000 };
		nanosleep(&ts, NULL);
	}
	const double ms = (now_ns() - w0) / 1e6;
	/* a fence ended by a reset: the reset's own end (the ring test, the others' commands re-emitted,
	 * the scheduler restarted, amdgpu_ring.c:820-835) comes right after the guilty fence signals;
	 * 100 ms more so the exit's teardown does not run into it */
	if (failed) {
		struct timespec ts = { 0, 100000000 };
		nanosleep(&ts, NULL);
	}
	size_t l = (size_t)snprintf(line, n, "[settle] the exit waited %.1f ms for the kernel's job timeout (bound %.0f ms: "
				    "amdgpu's 10 s lockup timeout + 2 s%s), the title's VM kept until then%s:", ms, bound / 1e6,
				    rearmed ? ", re-armed once after a reset" : "",
				    failed ? ", then 100 ms for the reset's end" : "");
	for (unsigned i = 0; i < nf && l < n; i++) {
		if (!f[i].waited)       /* signaled at the first look: not waited for */
			continue;
		char who[32], how[96];
		if (f[i].r == 1)
			snprintf(how, sizeof how, "still unsignaled at the bound");
		else if (f[i].r == 0)
			snprintf(how, sizeof how, "finished (0) after %.1f ms", f[i].ns / 1e6);
		else if (f[i].r == -ETIME)
			snprintf(how, sizeof how, "timed out by the kernel (-62 ETIME) after %.1f ms", f[i].ns / 1e6);
		else if (f[i].r == -ECANCELED)
			snprintf(how, sizeof how, "cancelled by its context's reset (-125 ECANCELED) after %.1f ms", f[i].ns / 1e6);
		else if (f[i].r == -ENODATA)
			snprintf(how, sizeof how, "ended by the kernel's soft recovery (-61 ENODATA) after %.1f ms", f[i].ns / 1e6);
		else
			snprintf(how, sizeof how, "ended with error %d after %.1f ms", f[i].r, f[i].ns / 1e6);
		if (f[i].sq)
			l += (size_t)snprintf(line + l, n - l, " %s #%u (fence %" PRIu64 ") %s;",
					      queue_name(f[i].queue, who, sizeof who), f[i].serial, f[i].seq, how);
		else
			l += (size_t)snprintf(line + l, n - l, " a write-back for %s on the system's VM (fence %" PRIu64 ") %s;",
					      queue_name(f[i].queue, who, sizeof who), f[i].seq, how);
	}
	if (l < n)
		snprintf(line + l, n - l, " %s\n", open ? "the bound passed: the exit regardless" : "every fence signaled");
	return open;
#endif
}

/* for the loader's trap and the end of a run (--run-for, the PS button): closes the queue and
 * waits up to timeout_ns for the buffers in it (so a run that stops at the next import still shows
 * what its last buffers did on the GPU, and no exit leaves the CP waiting at a gate only the worker
 * opens: the kernel then times the ring out and resets it); the buffers left. Only for the end:
 * a title thread that submits afterwards waits until the exit. A change of the title's memory waits
 * for no queue (sdk/PROPOSAL-vm-unmap-sync/proposal.md Amendment 1, A1: the pool keeps direct pages,
 * the quarantine flexible ones, ariel_agc_submit_mark; the console shows no such wait, level 3).
 * Buffers held for a label no GPU work left can write end the wait early (settle_held, its line printed
 * here). Then fix B (settle_kernel): a job left unsignaled on a ring is waited for until the kernel
 * times it out, its [settle] line printed here. */
unsigned ariel_agc_submit_settle(uint64_t timeout_ns)
{
	char held[640];
	unsigned left = wait_queue(timeout_ns, held, sizeof held);
	if (held[0]) {
		printf("%s", held);
		fflush(stdout);
	}
#if AGC_STOP_MUTATION != 1      /* fix B after the settle (not in m9: as before fix A) */
	char line[1024];
	if (settle_kernel(NULL, 2, line, sizeof line), line[0]) {
		printf("%s", line);
		fflush(stdout);
	}
#endif
	return left;
}

/*
 * Fix A (research/teardown-freeze.md, sections 1 and 6): the end of a stop or of the title's own exit
 * (the loader's ariel_stop and fault handler, the exits of kernel_process.c, libc_stdio.c,
 * pthread_thread.c, system_service.c, ariel_run.c). Without it the process exits while a queue
 * worker holds a buffer at a wait carried on the CPU whose writer is the graphics buffer on the GPU
 * (run 15: graphics #1361 waits at dword 661 for what the held compute #1205 writes, #1205 waits for
 * what #1361 writes at dword 438): the exit kills the worker, #1205 is never handed over, #1361 can
 * never finish, and the kernel times the ring out 10 s later, after the title's VM is gone (run 14's
 * faults). Here the process is marked ending first (ariel_agc_submit_exiting: the gates of the buffer
 * on the GPU open, and every later buffer's open before its submission with no hold for the display,
 * so no buffer carried out during the settle stops at a gate only its worker opens: the 2026-11-09
 * shape), the queues are closed (a title thread that submits waits until the exit) and the workers go
 * on: a hold still gets its GL2 write-backs and is handed over, so the exchange completes. The gates
 * are opened once more at the end.
 *
 * Ended early when no GPU work left can release the held buffers (settle_held), else bounded by
 * timeout_ns from the call, whatever happens (the callers give 3 s, as the import trap and
 * the run's end: a held exchange ends in milliseconds while the workers run; 3 s after job_stop's 2 s
 * and the stop dump's 2.5 s and one chunk (agc_dump.c) stays under the kernel's 10 s gfx timeout). A
 * caller that is a submission worker (its gettid equals
 * a queue's tid) cannot wait for its own queue's buffers: those are counted apart; once the other
 * queues are empty it waits, for the rest of the bound, for the fence of its own last submission
 * (the job it was carrying out when it stopped): a job that can still finish is not left on a ring;
 * one that can never finish is waited for until the kernel times it out (fix B, settle_kernel: its
 * own line appended to this one's, at most 12 s more). The queues' lock only by trylock, polled every 1 ms: a
 * fault on a thread that holds it (a report reading the title's memory under it) or a stop called
 * under it cannot deadlock; the settle then ends at the bound with "lock never free".
 * Async-signal use (the fault handler): trylock is one atomic exchange in glibc (no lock of its own,
 * though POSIX does not list it as async-signal-safe); gettid, clock_gettime and nanosleep are
 * system calls; snprintf as the handler already uses it; the own fence wait is the backend's
 * (libdrm's fence query, an ioctl on a stack argument) on the worker's own thread. A worker that
 * needs a lock the stopped thread holds (stdout's, the memory tables') waits; the settle then ends
 * at the bound. Other title threads keep running meanwhile (at most the bound).
 *
 * line: one log line saying what it did (buffers finished during it, left, on the caller's own queue
 * and its last fence, the time), and fix B's when it waited. The buffers left, the caller's own
 * included.
 */
/* fix B after a stop's settle: its line appended to the settle's (not in m9: as before fix A) */
static void settle_kernel_after(const struct subq *own, int own_fence, char *line, size_t n)
{
#if AGC_STOP_MUTATION == 1
	(void)own, (void)own_fence, (void)line, (void)n;
#else
	size_t l = strlen(line);
	if (l < n)
		settle_kernel(own, own_fence, line + l, n - l);
	l = strlen(line);
	if (n > 5u && l == n - 1u && line[l - 1u] != '\n')
		memcpy(line + n - 5u, "...\n", 5);     /* the text was cut: shown */
#endif
}

unsigned ariel_agc_submit_settle_stop(uint64_t timeout_ns, char *line, size_t n)
{
	const uint64_t t0 = now_ns();
	const pid_t me = (pid_t)syscall(SYS_gettid);
	struct subq *own = NULL;
	for (unsigned q = 0; q < AGC_QUEUES; q++) {
		struct subq *sq = q ? &g_cq[q - 1] : &g_gfx;
		if (__atomic_load_n(&sq->tid, __ATOMIC_ACQUIRE) == me)
			own = sq;
	}
	uint32_t done0[AGC_QUEUES] = { 0 };
	unsigned left = 0, own_left = 0, finished = 0;
	bool locked = false;
	char held[640] = "";            /* the early end's line (settle_held) */
	int own_fence = 2;              /* 2: not waited for (none submitted, or the others never emptied) */
/* controls: AGC_STOP_MUTATION 1 (test_agc_submit_m9) no settle, as before fix A; 2 (m10) a worker
 * waits for its own queue too; 3 (m11) a worker's own last submission not waited for; 4 (m12) the
 * process not marked ending (no gate opened before a buffer's submission during the settle) */
#if AGC_STOP_MUTATION == 1      /* control (test_agc_submit_m9): the stop does not settle, as before fix A */
	(void)timeout_ns;
	(void)done0;
	locked = true;
	for (unsigned q = 0; q < AGC_QUEUES; q++) {
		const struct subq *sq = q ? &g_cq[q - 1] : &g_gfx;
		if (sq == own)
			own_left = sq->n;
		else
			left += sq->n;
	}
#else
	/* what each queue finished before the stop, read before the process is marked ending: a buffer
	 * whose gate that opens can finish before the first trylock succeeds, and still counts as finished
	 * during the settle (lock-free, as the mark: the worker stores it atomically) */
	for (unsigned q = 0; q < AGC_QUEUES; q++)
		done0[q] = __atomic_load_n(q ? &g_cq[q - 1].done : &g_gfx.done, __ATOMIC_RELAXED);
#if AGC_STOP_MUTATION != 4      /* control (test_agc_submit_m12): the process not marked ending */
	ariel_agc_submit_exiting();     /* lock-free: the gates open, every later buffer's before it */
#endif
	struct settle_look look = { 0 };
	for (;;) {
		if (!pthread_mutex_trylock(&g_qlock)) {
			bool end;
			if (!locked)
				g_closing = true;
			left = own_left = finished = 0;
			for (unsigned q = 0; q < AGC_QUEUES; q++) {
				const struct subq *sq = q ? &g_cq[q - 1] : &g_gfx;
#if AGC_STOP_MUTATION == 2      /* control (test_agc_submit_m10): a worker's stop waits for its own queue too */
				left += sq->n;
#else
				if (sq == own)
					own_left = sq->n;
				else
					left += sq->n;
#endif
				finished += sq->done - done0[q];
			}
			locked = true;
			end = left && settle_held(&look, own, held, sizeof held);
			pthread_mutex_unlock(&g_qlock);
			if (!left || end)
				break;
		}
		if (now_ns() - t0 >= timeout_ns)
			break;
		struct timespec ts = { 0, 1000000 };
		nanosleep(&ts, NULL);
	}
	/* a worker's own last submission, for the rest of the bound (its own thread: no other reader) */
	uint64_t spent = now_ns() - t0;
#if AGC_STOP_MUTATION == 3      /* control (test_agc_submit_m11): the worker's own last submission not waited for */
	spent = timeout_ns;
#endif
	if (own && own->seq_set && locked && !left && spent < timeout_ns) {
		const struct agc_gpu_ops *g = ariel_agc_gpu();
		int r = own->queue ? g->cq_wait(own->queue, own->last_seq, timeout_ns - spent)
				   : g->wait(own->last_seq, timeout_ns - spent);
		own_fence = r == 0 ? 0 : r == 1 ? 1 : r;
	}
	ariel_agc_submit_open_gates();  /* once more: a buffer handed over during the settle */
#endif
	const double ms = (now_ns() - t0) / 1e6;
	if (!locked) {
		snprintf(line, n, "[settle] GPU queues not settled: their lock was never free in %.0f ms (held by the "
			 "stopping thread?); what they still hold stays on the GPU\n", ms);
		settle_kernel_after(own, own_fence, line, n);
		return 0;
	}
	char own_s[200] = "", who[32], fence[64];
	if (own) {
		if (own_fence == 0)
			snprintf(fence, sizeof fence, "its last submission finished");
		else if (own_fence == 1)
			snprintf(fence, sizeof fence, "its last submission still running at the bound");
		else if (own_fence < 0)
			snprintf(fence, sizeof fence, "its last submission's fence wait failed (%d)", own_fence);
		else
			snprintf(fence, sizeof fence, "its last submission not waited for");
		snprintf(own_s, sizeof own_s, "; %u on this thread's own %s, not carried out (its worker is the one "
			 "stopping), %s", own_left, queue_name(own->queue, who, sizeof who), fence);
	}
	snprintf(line, n, "[settle] GPU queues settled in %.1f ms: %u buffer(s) finished, %u left%s%s\n%s", ms,
		 finished, left, held[0] ? " (held on the CPU, the next line)" :
		 left ? " (the bound passed: they stay on the GPU)" : "", own_s, held);
	settle_kernel_after(own, own_fence, line, n);
	return left + own_left;
}

/*
 * Whether [va, va + len) holds an address the title's queued work still names (process.h;
 * sdk/PROPOSAL-vm-unmap-sync/proposal.md Amendment 1, B1): 1 the tessellation factor ring the title
 * set (sceAgcDriverSetTFRing) while a graphics buffer is queued (each graphics buffer's preamble
 * checks the ring in Ariel's tables at hand-over and writes its registers, agc_submit_gpu.c
 * preamble), 2 the label of a wait on memory carried on the CPU that a queued buffer will still
 * read (the worker reads it in the title's memory, wait_now: an unmapped label faults the worker).
 * Every such label is known: the cuts with `hold` of every queued buffer, less those of the buffer
 * being carried out that are past (next_hold); the held wait is the first of those. Not covered:
 * the labels of waits left on the GPU (the GPU reads them; struct job keeps the first
 * AGC_MAX_WAITS) and any other address a buffer names (the walk does not keep them). *at: the
 * first address named inside the range; 0 when nothing is named.
 *
 * The lock order: kernel_direct.c calls this with its memory lock g_mem held (MEM_LOCK, as for
 * ariel_agc_submit_mark under the quarantine); here agc_driver.c's lock (ariel_agc_tf_ring, a leaf)
 * is taken and released first, then g_qlock, and nothing else under it. The worker never takes the
 * memory tables while it holds g_qlock: it takes g_tbl (ariel_gpu_range, the preamble's ring check)
 * and g_mem (ariel_direct_quarantine_drain, a trylock) with g_qlock released; the title's thread
 * walks a buffer (ariel_gpu_range) before enqueue takes g_qlock. So g_mem -> g_qlock is the only
 * order of the two and no cycle is possible.
 */
int ariel_agc_submit_names(uint64_t va, uint64_t len, uint64_t *at)
{
	uint64_t end = va + len, ring;
	uint32_t ring_size;
	*at = 0;
	ariel_agc_tf_ring(&ring, &ring_size);
	int named = 0;
	pthread_mutex_lock(&g_qlock);
	if (ring && g_gfx.n && ring < end && va < ring + ring_size) {
		*at = ring > va ? ring : va;
		named = 1;
	}
	for (unsigned q = 0; q < AGC_QUEUES && !named; q++) {
		const struct subq *sq = q ? &g_cq[q - 1] : &g_gfx;
		for (unsigned i = 0; i < sq->n && !named; i++) {
			const struct job *j = &sq->q[(sq->head + i) % QUEUE_LEN];
#if AGC_NAMES_MUTATION == 1             /* control (make check, test_agc_submit_m5): next_hold ignored */
			for (unsigned k = 0; k < j->ncuts && !named; k++) {
#elif AGC_NAMES_MUTATION == 2           /* control (make check, test_agc_submit_m6): only the head buffer */
			for (unsigned k = i ? j->ncuts : !sq->busy ? 0 : sq->next_hold; k < j->ncuts && !named; k++) {
#else
			for (unsigned k = i || !sq->busy ? 0 : sq->next_hold; k < j->ncuts && !named; k++) {
#endif
				const struct agc_memwait *w = &j->cuts[k].mw;
				uint64_t wl = w->va + (w->wide ? 8u : 4u);
				if (j->cuts[k].hold && w->va < end && va < wl) {
					*at = w->va > va ? w->va : va;
					named = 2;
				}
			}
		}
	}
	pthread_mutex_unlock(&g_qlock);
	return named;
}

/* the mark of every buffer handed over so far (agc_private.h): each queue's serial; a queue's buffers
 * are carried out in order, so its `done` at or past the serial means all of them finished */
bool ariel_agc_submit_mark(struct agc_mark *m)
{
	bool pending = false;
	pthread_mutex_lock(&g_qlock);
	for (unsigned q = 0; q < AGC_QUEUES; q++) {
		const struct subq *sq = q ? &g_cq[q - 1] : &g_gfx;
		m->serial[q] = sq->serial;
		pending |= sq->done != sq->serial;
	}
	pthread_mutex_unlock(&g_qlock);
	return pending;
}

bool ariel_agc_submit_finished(const struct agc_mark *m)
{
	bool done = true;
#if AGC_MARK_MUTATION == 1      /* control (make check, test_agc_submit_m4): only the graphics queue judged */
	const unsigned queues = 1;
#else
	const unsigned queues = AGC_QUEUES;
#endif
	pthread_mutex_lock(&g_qlock);
	for (unsigned q = 0; q < queues && done; q++) {
		const struct subq *sq = q ? &g_cq[q - 1] : &g_gfx;
		done = (int32_t)(sq->done - m->serial[q]) >= 0;
	}
	pthread_mutex_unlock(&g_qlock);
	return done;
}

/*
 * One title buffer handed over on `queue` (0 graphics, else a compute queue the caller checked): the
 * packet's checks, the walk and its log, then the buffer on that queue's stream. `nth` counts the
 * calls of its kind (graphics, compute) for the log and the dump.
 */
static int submit(uint32_t queue, const struct agc_submit_packet *packet, unsigned nth)
{
	const char *fn = queue ? "sceAgcDriverSubmitAcb" : "sceAgcDriverSubmitDcb", *nm = fn + 12;   /* past "sceAgcDriver" */
	char msg[256];
	bool logged = nth <= LOGGED;
	if (logged && queue)
		printf("[call] %s(%#x, %p)\n", fn, queue, (const void *)packet);
	else if (logged)
		printf("[call] %s(%p)\n", fn, (const void *)packet);
	if (!packet || ((uintptr_t)packet & 7u)) {
		snprintf(msg, sizeof msg, "%s: a null or unaligned packet\n", fn);
		ariel_stop(msg);
	}
	const uint32_t *p = packet->addr;
	uint32_t dw = packet->dw_num;
	if (logged && queue)
		printf("[agcdriver] %s: queue %#x, %u dwords at %p, flags %#x\n", nm, queue, dw, (const void *)p,
		       packet->flags);
	else if (logged)
		printf("[agcdriver] %s: %u dwords at %p, flags %#x\n", nm, dw, (const void *)p, packet->flags);
	if (packet->flags) {
		snprintf(msg, sizeof msg, "%s: flags other than 0 (no source says what they mean)\n", fn);
		ariel_stop(msg);
	}
	if (!dw)
		return 0;
	if (!p || ((uintptr_t)p & 3u)) {
		snprintf(msg, sizeof msg, "%s: a null or unaligned command buffer\n", fn);
		ariel_stop(msg);
	}
	struct census c;
	memset(&c, 0, sizeof c);
	c.queue = queue;
	gpu(&c, (uint64_t)(uintptr_t)p, (uint64_t)dw * 4u, "the command buffer", 0, p[0]);
	if (!queue)
		ariel_agc_nop_draws(packet->addr, dw, nth);     /* ARIEL_AGC_NOP_DRAWS, a diagnosis */
	c.htile_diag = queue ? AGC_DIAG_HTILE_NONE : ariel_agc_diag_htile();
	walk(p, dw, &c);
	if (__builtin_expect(c.nop_work, false)) {
		nop_work_report(&c, nth);
		c.accepted = nop_work_accept(&c);
	}
	if (!queue) {
		diag_report(&c, nth);
		print_targets(&c);
	}
	if (logged || c.userptr) {
		char line[1024];
		int n = snprintf(line, sizeof line, "[agcdriver] %s: %u packets:", nm, c.packets);
		for (unsigned op = 0; op < 256; op++)
			if (c.by_op[op] && n < (int)sizeof line - 48)
				n += snprintf(line + n, sizeof line - n, " %s(%#x) %u", op_name(op), op, c.by_op[op]);
		printf("%s\n", line);
		printf("[agcdriver] %s: %u flip(s), %u rendering wait(s), %u release(s) with an interrupt, %u wait(s) on "
		       "memory on the GPU, %u carried on the CPU, %" PRIu64 " index-buffer bytes, %u range(s) in flexible "
		       "userptr memory; %u shader program(s) run, %u of them in userptr memory; %u jump(s) followed (%u "
		       "dwords), %u piece(s)\n", nm, c.flips, c.waits, c.interrupts, c.memwaits, c.cpu_waits, c.index_bytes,
		       c.userptr, c.shaders, c.shaders_userptr, c.jumps, c.followed, c.npieces);
		print_space("context", c.cx, 0x400u, 0x28000u);
		print_space("SH", c.sh, 0x400u, 0xb000u);
		print_space("uconfig", c.uc, 0x4000u, 0x30000u);
		/* each program's first words and the CRC-32 of its first 32 bytes, as the CPU sees them now
		 * (tests/agc/agc_cs prints the same CRC for an extracted shader) */
		for (unsigned k = 0; k < c.shaders && k < 16; k++) {
			const uint32_t *w = (const uint32_t *)(uintptr_t)c.shader_va[k];
			uint32_t crc = 0xffffffffu;
			for (unsigned b = 0; b < 32; b++) {
				crc ^= ((const uint8_t *)w)[b];
				for (int t = 0; t < 8; t++)
					crc = crc >> 1 ^ (0xedb88320u & (0u - (crc & 1u)));
			}
			printf("[agcdriver] %s: dword %u runs %#x = %#" PRIx64 ": %08x %08x %08x %08x %08x %08x %08x %08x"
			       " (CRC-32 of 32 bytes %08x)\n", nm, c.shader_at[k], c.shader_reg[k], c.shader_va[k], w[0], w[1],
			       w[2], w[3], w[4], w[5], w[6], w[7], ~crc);
		}
	}
	if (c.userptr) {
		snprintf(msg, sizeof msg, "%s: a range in flexible userptr memory: the submission's BO list is not "
			 "written yet\n", fn);
		ariel_stop(msg);
	}
	if (queue && !ariel_agc_gpu()->cq_submit) {
		snprintf(msg, sizeof msg, "%s: queue %#x: the compute queue's GPU side is not written yet "
			 "(sdk/PROPOSAL-compute-queue/proposal.md, Concretely 3)\n", fn, queue);
		ariel_stop(msg);
	}
	if (!queue)
		ariel_agc_dump(nth, p, dw);     /* ARIEL_SUBMIT_DUMP (agc_dump.c), a diagnosis */
	uint32_t serial = enqueue((uint64_t)(uintptr_t)p, dw, &c);
	census_free(&c);
	/* amendment 2: the waits carried on the CPU counted; each kind of wait left on the GPU named once */
	__atomic_add_fetch(&g_cpu_waits_run, c.cpu_waits, __ATOMIC_RELAXED);
	for (unsigned k = 0; k < GW_KINDS; k++)
		if (c.gpu_waits[k] && !__atomic_fetch_add(&g_gpu_waits_run[k], c.gpu_waits[k], __ATOMIC_RELAXED))
			printf("[waits] %s buffer #%u: a wait on memory %s stays on the GPU, in its job under the 2 s stop "
			       "(amendment 2; this kind is named once, counted in the summary)\n",
			       queue ? "a compute" : "the graphics queue's", serial, k_gw_kind[k]);
	if (logged && queue)
		printf("[agcdriver] %s: queue %#x buffer #%u queued, %u cut(s)\n", nm, queue, serial, c.ncuts);
	else if (logged)
		printf("[agcdriver] %s: buffer #%u queued, %u cut(s)\n", nm, serial, c.ncuts);
	return 0;
}

int sceAgcDriverSubmitDcb(const struct agc_submit_packet *packet)
{
	ARIEL_CALL_TIMED();
	static unsigned calls;
	return submit(0, packet, __atomic_add_fetch(&calls, 1, __ATOMIC_RELAXED));
}

/* the compute buffers handed over so far, every queue (the log's first ones) */
static unsigned g_acb_calls;

/*
 * sceAgcDriverSubmitAcb(queue, packet): a compute buffer on one of the title's compute queues
 * (sdk/PROPOSAL-compute-queue/proposal.md, Concretely 4). AnyPS5 6c1efc7 Submit/src/Acb.cpp:13-19 (level 3)
 * takes 0x20 <= queue < 0x59 (SubmissionRing.hpp:12) and throws on any other; they measured a fault
 * in the driver of a PS5 when given queue 0x1F (docs/dev/debt/libSceAgcDriver.md:54):
 * Ariel stops the run there. The packet is SubmitDcb's, flags 0 (Submission.cpp:484-493). Title C
 * reaches it through a wrapper that answers 0 for an empty buffer itself.
 */
int sceAgcDriverSubmitAcb(uint32_t queue, const struct agc_submit_packet *packet)
{
	ARIEL_CALL_TIMED();
	if (queue < AGC_CQ_FIRST || queue >= AGC_CQ_END) {
		char msg[160];
		snprintf(msg, sizeof msg, "sceAgcDriverSubmitAcb: queue %#x outside 0x20..0x58 (AnyPS5 throws; queue 0x1f "
			 "faulted on a PS5)\n", queue);
		ariel_stop(msg);
	}
	return submit(queue, packet, __atomic_add_fetch(&g_acb_calls, 1, __ATOMIC_RELAXED));
}

/*
 * sceAgcDriverSubmitMultiAcbs(queue, addrs, sizes_dw, count): AnyPS5 6c1efc7 Submit/src/Acb.cpp:21-27
 * and Dcb.cpp:16-32 (level 3): count 0 answers 0 before the queue is looked at; the queue must lie in
 * 0x20..0x57 (UnmeasuredSubmissionQueueEnd 0x58: one less than SubmitAcb's); then each buffer i in
 * order as SubmitAcb(queue, {addrs[i], sizes_dw[i], flags 0}), and 0. A null array, or a null buffer
 * with a size, is a defect AnyPS5 throws on: Ariel stops the run. Titles A and C's job manager
 * import it.
 */
int sceAgcDriverSubmitMultiAcbs(uint32_t queue, uint32_t *const *addrs, const uint32_t *sizes_dw, uint32_t count)
{
	ARIEL_CALL_HOT("%#x, %p, %p, %u", queue, (const void *)addrs, (const void *)sizes_dw, count);
	if (!count)
		return 0;
	if (queue < AGC_CQ_FIRST || queue >= AGC_CQ_MULTI_END) {
		char msg[160];
		snprintf(msg, sizeof msg, "sceAgcDriverSubmitMultiAcbs: queue %#x outside 0x20..0x57 (AnyPS5 throws)\n",
			 queue);
		ariel_stop(msg);
	}
	if (!addrs || !sizes_dw)
		ariel_stop("sceAgcDriverSubmitMultiAcbs: a null array (AnyPS5 throws)\n");
	for (uint32_t i = 0; i < count; i++) {
		if (sizes_dw[i] && !addrs[i])
			ariel_stop("sceAgcDriverSubmitMultiAcbs: a null command buffer with a size (AnyPS5 throws)\n");
		struct agc_submit_packet pk = { .addr = addrs[i], .dw_num = sizes_dw[i] };
		submit(queue, &pk, __atomic_add_fetch(&g_acb_calls, 1, __ATOMIC_RELAXED));
	}
	return 0;
}

/* sceAgcDriverAgrSubmitDcb(packet): the same submission as sceAgcDriverSubmitDcb in AnyPS5 6c1efc7
 * libSceAgcDriver/Submit/src/Dcb.cpp:152-165 (both call Submit(packet, 0)); title B uses it */
int sceAgcDriverAgrSubmitDcb(const struct agc_submit_packet *packet)
{
	return sceAgcDriverSubmitDcb(packet);
}

/* sceAgcDriverSubmitMultiDcbs(addrs, sizes_dw, count) and sceAgcDriverAgrSubmitMultiDcbs: AnyPS5
 * 6c1efc7 libSceAgcDriver/Submit/src/Dcb.cpp:16-32,158-170 (level 3): count 0 answers 0; else
 * each buffer i is submitted as sceAgcDriverSubmitDcb({addrs[i], sizes_dw[i], flags 0}), in order,
 * and the call answers 0. A null array, or a null buffer with a size, is a defect AnyPS5 throws
 * on: Ariel stops the run. Title A and C's job manager and executable import both. */
int sceAgcDriverSubmitMultiDcbs(uint32_t *const *addrs, const uint32_t *sizes_dw, uint32_t count)
{
	ARIEL_CALL_HOT("%p, %p, %u", (const void *)addrs, (const void *)sizes_dw, count);
	if (!count)
		return 0;
	if (!addrs || !sizes_dw)
		ariel_stop("sceAgcDriverSubmitMultiDcbs: a null array (AnyPS5 throws)\n");
	for (uint32_t i = 0; i < count; i++) {
		if (sizes_dw[i] && !addrs[i])
			ariel_stop("sceAgcDriverSubmitMultiDcbs: a null command buffer with a size (AnyPS5 throws)\n");
		struct agc_submit_packet pk = { .addr = addrs[i], .dw_num = sizes_dw[i] };
		sceAgcDriverSubmitDcb(&pk);
	}
	return 0;
}

int sceAgcDriverAgrSubmitMultiDcbs(uint32_t *const *addrs, const uint32_t *sizes_dw, uint32_t count)
{
	return sceAgcDriverSubmitMultiDcbs(addrs, sizes_dw, count);
}
