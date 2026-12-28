// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board probe of a title's compute queue (sdk/PROPOSAL-compute-queue/amendment-1.md, amendment
 * 1, F3 A, Concretely 5; tests/plans/system-cq.tests `probe-compute`; no screen, no sudo, but ONLY WITH
 * THE AUTHOR AT THE BOARD: the compute ring is the one Mesa turns off on this chip, mesa
 * ac_gpu_info.c:486-489). It picked 1B over the graphics-ring fallback on 2026-11-13 (both paths
 * 128 checks, 0 bad, 20261113-133922-system-cq; the fallback removed, F2 A) and stays as 1B's
 * regression probe.
 *
 *   cq_probe              1B: an amdgpu context of the queue's own on compute ring 0
 *   cq_probe --cuts graphics:N | compute:N | draw:N
 *                         3. below, alone: one queue, N releases (tests/plans/system-cuts.tests)
 *   cq_probe --cuts called:<packet>:N
 *                         4. below: a packet inside an IB the system's IB calls (the same plan)
 *   cq_probe --selftest   the judges and their controls on CPU data (no GPU)
 *
 * Everything goes the way a title's work goes: the buffers are written with Ariel's libSceAgc
 * (agc_cb.c: sceAgcCbSetShRegisterRangeDirect, sceAgcCbDispatch, sceAgcCbReleaseMem,
 * sceAgcAcbWaitRegMem, sceAgcAcbCopyData) into direct memory, the shaders' code is in direct
 * memory too, and they are handed over with sceAgcDriverSubmitDcb (the graphics ring: the
 * reference) and sceAgcDriverSubmitAcb on queue 0x20 (the path under test). The walk, the
 * system's preambles, marks and workers are the real ones (agc_submit.c, agc_submit_gpu.c).
 *
 * 1. Results. The SDK's two deterministic compute shaders, tests/compute/fill.asb (hand-written ISA, user
 *    SGPRs) and tests/compute/fill_cl.asb (LLVM, kernarg pointer): dst[wg * 64 + tid] = value. Each at
 *    1, 64 and 16,384 workgroups of 64 threads and five values, once in a graphics buffer into R
 *    and once in a compute buffer into C, each output between two guards of 1,024 words; the
 *    words of the output start as MARK, so a word not written shows. Judged: R holds the value in
 *    every word (the reference is right), the guards of R and C intact, C equal to R word for word.
 *    The dispatch state is ariel_cmd_dispatch()'s (sdk compute.c), register for register, in the
 *    console's packets. Control: one more round with the value changed on the compute side only
 *    must give a difference in every output word, counted.
 * 2. Waits and timestamps. A graphics buffer releases four labels, each after a dispatch of
 *    16,384 workgroups (so the releases are apart in time) and each after a timestamp of its own
 *    (RELEASE_MEM data select 3, mesa sid.h EOP_DATA_SEL_TIMESTAMP, into G[k]). A compute buffer,
 *    submitted FIRST, waits for label k (WAIT_REG_MEM equal 1) and copies the GPU timestamp
 *    (COPY_DATA source 9, mesa sid.h COPY_DATA_TIMESTAMP, 64 bits) into T[k], four distinct
 *    addresses. Judged: the four T non-zero, strictly increasing, each T[k] >= G[k] (the copy
 *    after the release it waited for; RADV takes both packets as the same GPU clock:
 *    radv_write_timestamp writes COPY_DATA at the top of pipe and RELEASE_MEM otherwise).
 *    Control: the same with the four copies into one address (title C's buffer as its log shows
 *    it) must fail that judge (only one slot written).
 * 3. Cuts past the kernel's IB limit (--cuts; agc_submit.c "A job past the kernel's IB limit"): a buffer
 *    of N interrupt releases between the state of a fill and its DISPATCH_DIRECT (cqp_cuts), once with
 *    each shader. The plan's N: in one job (40), past one (100), far past (400), on the graphics ring
 *    (the runs called from one IB) or on the compute queue (further jobs, the registers written
 *    again). Judged: both fills whole, the guards intact, the release word holding N, one event per
 *    release in their order. Control: the second output judged against the first one's value must
 *    differ in every word. draw:N, graphics ring: two offscreen triangles whose context state other
 *    runs set (cqp_draws). Judged per target: every pixel inside has its color, every one outside the
 *    clear value (tests/graphics/tri_ref.h; within 1/32 pixel of an edge not judged), the guards.
 *    Control: the second target judged against the first one's color fails in every inside pixel.
 *    A wrong result ends the command: nothing more is handed to the GPU.
 * 4. Packets in a called IB (--cuts called:atomic|load-sh|load-uc|clear-state|wait-mem|wait-cpu|load-cx|
 *    gate|gate-flip|pixel-pipe|cb-data|all:N, N 96 or more: the graphics job is then past the kernel's 192 IBs and its runs
 *    are called). The packets title I puts in such buffers whose evidence for a called IB is this program's
 *    alone, and a rendering wait's gate, written with the title's own calls (cq_probe_cb.h, "The packets
 *    title I puts"), each judged by what it does to a fill, a draw, a label or the GPU's clock. What the
 *    library does not let in yet (agc_submit.c shown_in_called_ib, GATE_SHOWN_IN_CALLED_IB) it lets in for
 *    this program, built with AGC_CALLED_PROBE, in the case that measures it. Each case hands over, in
 *    order, and goes on only while every result is the expected one:
 *      control   N releases, the packets measured replaced by NOPs of their length: the judge must see
 *                exactly what a CP that ignores them leaves;
 *      own IBs   40 releases, the packets in place: 83 IBs side by side, nothing called, as the title's
 *                shorter buffers run them today. A wrong result here is the buffer's, not the call's;
 *      called    N releases, the packets in place: 4 IBs. The answer.
 *    `pixel-pipe` and `cb-data` are not in `all`. `atomic` and `all` end with the pop's block, which puts the library's label
 *    back. The gates go the
 *    library's whole path: its worker asks the stand-in for libSceVideoOut below whether the buffer is
 *    still on the screen, which says yes for 50 ms, then writes the array and says no, and the worker opens
 *    the gate. The waits' labels
 *    and stamps lie in a page mapped again uncached (AMDGPU_VM_MTYPE_UC): the CP sees a CPU write only
 *    so (docs/BOARD-FACTS/hardware-ngg-cp-shaders.md). A wait that never ends is the 2 s stop (exit 7).
 *    sceAgcInit(7), title I's version, runs first: its preamble, its label, its defaults list.
 * What this judges: two shaders, three sizes, the wait / copy order; not the compute queue in
 * general (Mesa's failures came from thousands of CTS cases). The verdict line says so.
 *
 * Exit: 0 every check held and both controls were seen; 1 setup (device, memory, shader); 3 a
 * check failed or a control was not seen; 7 a stop by name (the walk, a cut or a fence not reached
 * in 2 s), printed as [stop].
 */
#include <amdgpu.h>
#include <amdgpu_drm.h>
#include <getopt.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "ariel/compute.h"
#include "ariel/device.h"
#include "ariel/draw.h"
#include "ariel/heap.h"
#include "ariel/shader.h"
#include "agc_private.h"
#include "process.h"
#include "../tests/graphics/tri_ref.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

/* the system's other libraries, as the submission calls them: no display, no interrupts here; the port the
 * gates of part 4 name is this program's (below) */
int ariel_videoout_is_open(int handle);
bool ariel_agc_workload_stream_registered(uint32_t id) { return false; }   /* no stream registered here */
int sceVideoOutSubmitFlip(int handle, int index, int mode, int64_t arg) { return -1; }
int ariel_videoout_submit_flip_gpu(int handle, int index, int mode, int64_t arg, uint32_t gpu_ns, uint32_t extra_ns,
				   uint32_t gpu_flags);
void ariel_videoout_gpu_source(int (*take)(uint32_t *gpu_ns, uint32_t *extra_ns)) { }
int ariel_videoout_slot_at(uint64_t va, int *handle, uint64_t *meta) { return -1; }
int ariel_videoout_buffer_busy(int handle, int index);
/* part 3: the events, which come with the contexts 0, 1, 2 .. in order */
static unsigned g_events, g_events_bad;
void ariel_agc_eop_interrupt(uint32_t queue, uint32_t context)
{
	g_events_bad += context != g_events;
	__atomic_store_n(&g_events, g_events + 1u, __ATOMIC_RELEASE);   /* part 4 waits for one */
}
void ariel_agc_eos_event(uint32_t queue) { }
void ariel_agc_tf_ring(uint64_t *base, uint32_t *size) { *base = 0, *size = 0; }
void ariel_agc_hs_offchip(uint32_t out[2]) { out[0] = 0, out[1] = 0; }
/* sceAgcInit (agc.c) in part 4 only: before it the preambles write no internal defaults */
int sceKernelIsTrinityMode(void) { return 0; }         /* kernel_time.c's answer, the base console */
int sceAgcInit(uint32_t version);
int ariel_direct_bo_at(uint64_t va, uint64_t len, amdgpu_bo_handle *bo, uint64_t *offset);

int ariel_memory_init(struct ariel_device *d);
int sceKernelAllocateMainDirectMemory(size_t len, size_t alignment, int memory_type, int64_t *out);
int sceKernelMapDirectMemory(void **addr, size_t len, int prot, int flags, int64_t start, size_t alignment);

struct cb {
	uint32_t *bottom, *top, *cursor_up, *cursor_down;
	bool (*callback)(struct cb *cb, uint32_t dwords, void *user_data);
	void *user_data;
	uint32_t reserved_dw;
};
uint32_t *sceAgcCbSetShRegisterRangeDirect(struct cb *buf, uint32_t offset, const uint32_t *values, uint32_t count);
uint32_t *sceAgcCbDispatch(struct cb *buf, uint32_t x, uint32_t y, uint32_t z, uint32_t modifier);
uint32_t *sceAgcCbReleaseMem(struct cb *buf, uint8_t action, uint16_t gcr, uint8_t dst, uint8_t cache_policy,
			     const volatile void *address, uint8_t data_sel, uint64_t data, uint16_t gds_offset,
			     uint16_t gds_size, uint8_t interrupt, uint32_t ctx_id);
uint32_t *sceAgcAcbWaitRegMem(struct cb *buf, uint8_t size, uint8_t compareFunction, uint8_t cachePolicy,
			      const volatile void *address, uint64_t reference, uint64_t mask, uint32_t pollCycles);
uint32_t *sceAgcAcbCopyData(struct cb *buf, uint8_t dst, uint8_t dstCachePolicy, uint64_t dstAddress, uint8_t src,
			    uint8_t srcCachePolicy, uint64_t srcAddressOrImmediate, uint8_t itemSize,
			    uint8_t writeConfirm);
struct pair { uint32_t offset, value; };
uint32_t *sceAgcDcbWaitRegMem(struct cb *buf, uint8_t size, uint8_t compareFunction, uint8_t operation, uint8_t cachePolicy,
			      const volatile void *address, uint64_t reference, uint64_t mask, uint32_t pollCycles);
uint32_t *sceAgcDcbCopyData(struct cb *buf, uint8_t dst, uint8_t dstCachePolicy, uint64_t dstAddress, uint8_t src,
			    uint8_t srcCachePolicy, uint64_t srcAddressOrImmediate, uint8_t itemSize,
			    uint8_t writeConfirm);
uint32_t *sceAgcDcbContextStateOp_0100(struct cb *buf, uint32_t operation);
uint32_t *sceAgcDcbCondExec(struct cb *buf, const volatile uint32_t *address, uint32_t numDwords);
uint32_t *sceAgcDcbWriteData(struct cb *buf, uint8_t dst, uint8_t cachePolicy, uint64_t address, const void *data,
			     uint32_t numDwords, uint8_t increment, uint8_t writeConfirm);
uint32_t *sceAgcCbNop(struct cb *buf, uint32_t sizeInDwords);
uint32_t *sceAgcDcbEventWrite(struct cb *buf, uint8_t eventType, const volatile void *address);
uint32_t *sceAgcDcbSetFlip(struct cb *buf, uint32_t videoOutHandle, int32_t displayBufferIndex, uint32_t flipMode,
			   int64_t flipArg);
uint32_t *sceAgcDcbWaitUntilSafeForRendering(struct cb *buf, uint32_t videoOutHandle, uint32_t displayBufferIndex);
uint32_t *sceAgcDcbSetCxRegistersIndirect(struct cb *buf, const volatile struct pair *regs, uint32_t count);
int sceAgcSetCxRegIndirectPatchSetAddress(uint32_t *cmd, const volatile struct pair *regs);
int sceAgcSetCxRegIndirectPatchAddRegisters(uint32_t *cmd, uint32_t numRegs);
uint32_t *sceAgcDcbSetShRegistersIndirect(struct cb *buf, const volatile struct pair *regs, uint32_t count);
uint32_t *sceAgcDcbSetUcRegistersIndirect(struct cb *buf, const volatile struct pair *regs, uint32_t count);
int sceAgcSetShRegIndirectPatchSetAddress(uint32_t *cmd, const volatile struct pair *regs);
int sceAgcSetUcRegIndirectPatchSetAddress(uint32_t *cmd, const volatile struct pair *regs);
int sceAgcSetShRegIndirectPatchAddRegisters(uint32_t *cmd, uint32_t numRegs);
int sceAgcSetUcRegIndirectPatchAddRegisters(uint32_t *cmd, uint32_t numRegs);
struct agc_submit_packet { uint32_t *addr; uint32_t dw_num; uint8_t flags; uint8_t reserved[3]; };
int sceAgcDriverSubmitDcb(const struct agc_submit_packet *packet);
int sceAgcDriverSubmitAcb(uint32_t queue, const struct agc_submit_packet *packet);
void ariel_agc_submit_drain(void);

#include "cq_probe_cb.h"

/* tests/compute/fill.asb and tests/compute/fill_cl.asb, embedded by the Makefile (blob2c.py) */
extern const unsigned char cq_probe_fill[], cq_probe_fill_cl[];
extern const size_t cq_probe_fill_size, cq_probe_fill_cl_size;
/* the triangle's shaders, tests/graphics/tri_vs.asb and tri_fs.asb, embedded for the system's own pass */
extern const unsigned char ariel_sys_tri_vs[], ariel_sys_tri_fs[];
extern const size_t ariel_sys_tri_vs_size, ariel_sys_tri_fs_size;

#define QUEUE   0x20u                   /* the title's first compute queue (AGC_CQ_FIRST) */
#define GUARD   0xA5A5A5A5u
#define MARK    0xDEADBEEFu
#define GUARD_DW 1024u
#define MAX_WGS 16384u
#define WG      64u
#define CMD_DW  16384u

/* direct memory, one 16 MiB mapping: */
#define OFF_CODE   0x000000u            /* the two shaders, 4 KiB each */
#define OFF_KARG   0x002000u            /* kernarg blocks, 64 bytes each */
#define OFF_LABEL  0x003000u            /* labels L[k], then G[k], then T[k], 64 bytes apart */
#define OFF_TRI    0x008000u            /* the triangle's two shaders, 4 KiB each */
#define OFF_GCMD   0x010000u            /* the graphics buffer */
#define OFF_CCMD   0x030000u            /* the compute buffer */
#define OFF_R      0x100000u            /* guard, output, guard: the reference */
#define OFF_C      0x600000u            /* the same: the path under test */
/* part 4: */
#define OFF_PAIRS  0x004000u            /* the register arrays */
#define OFF_QUERY  0x005000u            /* the occlusion queries' results, 4 KiB each with their guards */
#define N_OUT      (CQC_FILLS + CQC_TARGETS)
#define OFF_OUT(k) (0x100000u + (k) * 0x80000u) /* N_OUT outputs, each guard, output, guard: the fills, the targets */
#define OFF_LONG   0x800000u            /* the long dispatches' output, 4 MiB */
#define OFF_UC     0xC00000u            /* the waits' labels, the stamps, the gates' arrays, the slots: uncached */
_Static_assert(OFF_OUT(N_OUT) <= OFF_LONG && OFF_LONG + MAX_WGS * WG * 4u <= OFF_UC, "part 4's outputs overlap");
#define UC_LEN     0x10000u
#define OFF_COPY   0xC40000u            /* cb-data's two copies of the target's pixels, between guards */
#define OFF_DEPTH  0xD00000u            /* the depth target, on the next 64 KiB */
#define DIRECT_LEN 0x1000000u

static int g_bad, g_checks;
static void check(bool ok, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void check(bool ok, const char *fmt, ...)
{
	g_checks++;
	if (ok)
		return;
	g_bad++;
	va_list ap;
	va_start(ap, fmt);
	printf("[bad] ");
	vprintf(fmt, ap);
	printf("\n");
	va_end(ap);
}

/* ---- the judges (pure; --selftest runs them on CPU data with their controls) ---- */

/* words of a and b that differ; the first one in *first (n if none) */
static size_t diff_words(const volatile uint32_t *a, const volatile uint32_t *b, size_t n, size_t *first)
{
	size_t d = 0;
	*first = n;
	for (size_t i = 0; i < n; i++)
		if (a[i] != b[i] && !d++)
			*first = i;
	return d;
}

/* words of p that are not v */
static size_t not_value(const volatile uint32_t *p, size_t n, uint32_t v)
{
	size_t d = 0;
	for (size_t i = 0; i < n; i++)
		d += p[i] != v;
	return d;
}

/* the timestamps judge: T[0..3] non-zero, strictly increasing, T[k] >= G[k]. 0, or the first k that
 * fails (1-based) with the reason */
static int judge_ts(const volatile uint64_t *g, const volatile uint64_t *t, unsigned stride, const char **why)
{
	for (unsigned k = 0; k < 4; k++) {
		uint64_t tk = t[k * stride], gk = g[k * stride];
		if (!tk)
			return *why = "a copy left its slot 0", (int)k + 1;
		if (k && tk <= t[(k - 1) * stride])
			return *why = "not after the previous copy", (int)k + 1;
		if (!gk)
			return *why = "the graphics release wrote no timestamp", (int)k + 1;
		if (tk < gk)
			return *why = "the copy before the release it waited for", (int)k + 1;
	}
	return 0;
}

/* the pixels of a target that are not what triangle t leaves there; *in: the inside pixels judged */
static size_t tri_wrong(const volatile uint32_t *px, const struct ariel_color_target *rt, const struct tri_ref *t,
			uint32_t color, uint32_t clear, size_t *in)
{
	size_t d = 0;
	*in = 0;
	for (unsigned y = 0; y < rt->height; y++)
		for (unsigned x = 0; x < rt->width; x++) {
			const int cl = tri_ref_classify(t, x + 0.5, y + 0.5);
			*in += cl == TRI_IN;
			d += cl != TRI_EDGE && px[y * (rt->pitch_bytes / 4u) + x] != (cl == TRI_IN ? color : clear);
		}
	return d;
}

/* part 4: what one submission left */
struct seen {
	size_t fill[2], words;          /* words of outputs 0 and 1 not theirs, of words */
	size_t decoy;                   /* words of the decoy output written */
	size_t px[8], in;               /* pixels of targets 0-7 not theirs (4 the pushed one, 5 the one drawn after the
					 * push, whichever they are); a target's inside pixels */
	size_t cx_decoy;                /* words of target 8 written */
	uint32_t label[2];              /* the library's label */
	uint32_t slot[4];               /* and as the CP read it: right behind the ATOMIC, and in a later run */
	uint64_t clock[CQC_CLOCKS];
	uint64_t held_ns, delay_ns;     /* the GPU's time across the CPU's wait; the CPU's before its write */
	struct {
		size_t late, early;     /* words of the fill behind the gate that are not the array's last value, its first */
		uint64_t held_ns, delay_ns;     /* the GPU's time across the gate; the CPU's from the worker's first
						 * question to the answer that opens it, 0: never asked */
	} gate[2];
	unsigned flips, flips_bad;      /* carried out, not in their place or not with their arguments */
	struct pps_result query[2];     /* and what pps_check says, asked for the draw's samples */
	enum pps_verdict counted[2];
	size_t query_px;                /* pixels of target 8 not the two rectangles' */
	size_t cb_new[2], cb_old[2];    /* words of each copy that are the draw's color, that are the ones before it */
	size_t cb_px;                   /* pixels of target 8 not cb-data's rows, once the job has ended */
};
#define CPU_DELAY_NS 50000000ull

/* Whether `s` is what the packets of the one case `what` (CQC_*) leave, or, with control, what is left when the
 * CP ignores them; op: the ATOMIC's operation. The CPU's wait: the GPU must show 4/5 of the delay the
 * CPU measured, from its sight of the release before the wait to its write: the stamp before the
 * wait may be later than that sight by the CP's way to it (microseconds), and 1/5 of 50 ms is far above
 * that; ignored, the two stamps are neighbours. A gate: the same, from the worker's first question, which
 * comes once the mark before the gate is seen; and its fill has the value written just before the opening. */
static bool called_ok(unsigned what, const struct seen *s, bool control, unsigned op)
{
	const uint64_t *t = s->clock;
	switch (what) {
	case CQC_ATOMIC: {
		const bool pushed = !control && op == 3u;
		return s->label[0] == pushed && s->label[1] == !pushed && s->slot[0] == pushed && s->slot[1] == !pushed &&
		       s->slot[2] == pushed && s->slot[3] == !pushed;
	}
	case CQC_LOAD_SH:
		return control ? s->fill[0] == s->words && s->fill[1] == s->words && s->decoy == s->words &&
				 s->px[0] == s->in && s->px[1] == s->in :
				 !s->fill[0] && !s->fill[1] && !s->decoy && !s->px[0] && !s->px[1];
	case CQC_LOAD_UC:               /* a point list leaves a few pixels at most */
		return control ? s->px[2] > s->in / 2u && s->px[3] > s->in / 2u : !s->px[2] && !s->px[3];
	case CQC_CLEAR:                 /* ignored: the last draw lands on target 5, over the other's */
		return control ? s->px[4] == s->in && s->px[5] == s->in : !s->px[4] && !s->px[5];
	case CQC_WAIT_MEM:
		for (unsigned k = 0; k < 6; k += 3) {   /* g, t, t' */
			if (!t[k] || !t[k + 1] || t[k + 1] >= t[k] || t[k + 2] <= t[k + 1])
				return false;           /* also when the wait had nothing to hold for */
			if ((t[k + 2] >= t[k]) == control)
				return false;
		}
		return true;
	case CQC_WAIT_CPU:
		return t[CQC_T2] && t[CQC_T2B] > t[CQC_T2] && s->delay_ns &&
		       (s->held_ns >= s->delay_ns / 5u * 4u) != control;
	case CQC_LOAD_CX:               /* ignored: both draws land on target 8 */
		return control ? s->px[6] == s->in && s->px[7] == s->in && s->cx_decoy >= s->in :
				 !s->px[6] && !s->px[7] && !s->cx_decoy;
	case CQC_GATE:
	case CQC_GATE_FLIP: {
		const unsigned g = what == CQC_GATE_FLIP;
		const uint64_t *k = t + (g ? CQC_T4 : CQC_T3);  /* t, t', g */
		if (!k[0] || k[1] <= k[0] || k[2] <= k[1] || (g && (s->flips != 1u || s->flips_bad)))
			return false;
		return control ? !s->gate[g].delay_ns && s->gate[g].held_ns < CPU_DELAY_NS / 5u * 4u && !s->gate[g].early :
				 s->gate[g].delay_ns >= CPU_DELAY_NS &&
				 s->gate[g].held_ns >= s->gate[g].delay_ns / 5u * 4u && !s->gate[g].late;
	}
	case CQC_PIXEL_PIPE:            /* ignored: no word written, the guards whole; the draws are there both times */
		for (unsigned k = 0; k < 2; k++)
			if (s->query_px || (control ? s->counted[k] != PPS_NOT_READY || s->query[k].nready || s->query[k].sum :
						      s->counted[k] != PPS_OK))
				return false;
		return true;
	case CQC_CB_DATA:               /* ignored: most pixels not in memory yet at the copy, though there at the end. The
					 * first copy is not judged (cq_probe_cb.h) */
		return !s->cb_px && (control ? s->cb_old[1] > CQC_CB_WORDS / 2u && s->cb_new[1] + s->cb_old[1] == CQC_CB_WORDS :
					       s->cb_new[1] == CQC_CB_WORDS);
	}
	return false;
}

/* part 4's judge on made-up results: right, and each packet ignored */
static void selftest_called(void)
{
	static const unsigned cases[] = { CQC_ATOMIC, CQC_LOAD_SH, CQC_LOAD_UC, CQC_CLEAR, CQC_WAIT_MEM, CQC_WAIT_CPU,
					  CQC_LOAD_CX, CQC_GATE, CQC_GATE_FLIP, CQC_PIXEL_PIPE, CQC_CB_DATA };
	const struct seen right = { .words = 4096, .in = 8000, .label = { 1, 0 }, .slot = { 1, 0, 1, 0 }, .held_ns = 50000000,
				    .delay_ns = 50100000,
				    .clock = { 200, 100, 210, 400, 300, 410, 500, 5000500, 6000000, 11000000, 11000100,
					       12000000, 17000000, 17000100 },
				    .gate = { { 0, 4096, 50000000, 50100000 }, { 0, 4096, 50000000, 50100000 } }, .flips = 1,
				    .cb_new = { CQC_CB_WORDS, CQC_CB_WORDS } };
	const struct seen missing = { .fill = { 4096, 4096 }, .words = 4096, .decoy = 4096, .in = 8000,
				      .px = { 8000, 8000, 7997, 7997, 8000, 8000, 8000, 8000 }, .cx_decoy = 8100,
				      .label = { 0, 1 }, .slot = { 0, 1, 0, 1 }, .held_ns = 300,
				      .delay_ns = 50100000,
				      .clock = { 200, 100, 101, 400, 300, 301, 500, 530, 600, 630, 700, 800, 830, 900 },
				      .gate = { { 4096, 0, 300, 0 }, { 4096, 0, 300, 0 } }, .flips = 1,
				      .cb_old = { CQC_CB_WORDS, CQC_CB_WORDS },
				      .counted = { PPS_NOT_READY, PPS_NOT_READY } };       /* right: PPS_OK is 0 */
	for (unsigned k = 0; k < sizeof cases / sizeof cases[0]; k++) {
		check(called_ok(cases[k], &right, false, 3), "called: case %u: the right result passes", k);
		check(!called_ok(cases[k], &missing, false, 3), "control: called: case %u: an ignored packet is seen", k);
		check(called_ok(cases[k], &missing, true, 3), "called: case %u: the control's result is known", k);
		check(!called_ok(cases[k], &right, true, 3), "control: called: case %u: a control that did the work is seen", k);
	}
	struct seen s = right;
	s.clock[CQC_T1B] = 399;
	check(!called_ok(CQC_WAIT_MEM, &s, false, 3), "control: called: a later run's wait that let go early is seen");
	s = right, s.clock[CQC_T0] = 205;
	check(!called_ok(CQC_WAIT_MEM, &s, false, 3), "control: called: a wait with nothing to hold for is not a pass");
	s = right, s.px[5] = 1;
	check(!called_ok(CQC_CLEAR, &s, false, 3), "control: called: one wrong pixel is seen");
	s = right, s.slot[0] = 0, s.slot[1] = 1;
	check(!called_ok(CQC_ATOMIC, &s, false, 3), "control: called: a label swapped only after the packet behind it is seen");
	s = right, s.cx_decoy = 8100, s.px[7] = 8000;
	check(!called_ok(CQC_LOAD_CX, &s, false, 3), "control: called: a context load lost before a later run is seen");
	s = right, s.gate[0].late = 4096, s.gate[0].early = 0;
	check(!called_ok(CQC_GATE, &s, false, 3), "control: called: an array read before the gate opened is seen");
	s = right, s.gate[0].held_ns = 300;
	check(!called_ok(CQC_GATE, &s, false, 3), "control: called: a gate the CP went past is seen");
	s = right, s.flips_bad = 1;
	check(!called_ok(CQC_GATE_FLIP, &s, false, 3), "control: called: a flip out of its place is seen");
	s = right, s.flips = 0;
	check(!called_ok(CQC_GATE_FLIP, &s, false, 3), "control: called: a flip that never came is seen");
	/* the queries' results through the checker: 16 backends that share the draw's samples */
	for (unsigned t = 0; t < 4; t++) {
		static uint32_t area[PPS_AREA_BYTES / 4u];
		const uint64_t want = (uint64_t)k_cqc_rect[1].w * k_cqc_rect[1].h;
		cqp_area(area);
		for (unsigned b = 0; b < PPS_RBS; b++)
			for (unsigned e = 0; e < 2; e++) {
				const uint64_t v = PPS_READY | (1000u + b + (e ? want / PPS_RBS * (t == 1u ? 2u : 1u) : 0));
				if (t != 2u || b != 15u || !e)
					memcpy(area + PPS_RES_OFF / 4u + 4u * b + 2u * e, &v, 8);
			}
		area[PPS_RES_OFF / 4u - 1u] ^= t == 3u;
		s = right, s.counted[1] = pps_check(area, want, &s.query[1]);
		check(called_ok(CQC_PIXEL_PIPE, &s, false, 3) == !t, "%scalled: an occlusion query: %s", t ? "control: " : "",
		      t == 0 ? "the draw's samples pass" : t == 1u ? "a second draw counted is seen" :
		      t == 2u ? "a word never written is seen" : "a write before the results is seen");
	}
	s = right, s.query_px = 1;
	check(!called_ok(CQC_PIXEL_PIPE, &s, false, 3), "control: called: a draw missing under the query is seen");
	s = right, s.cb_new[1]--, s.cb_old[1]++;
	check(!called_ok(CQC_CB_DATA, &s, false, 3), "control: called: one old pixel in the copy is seen");
	s = right, s.cb_new[1] = 0;
	check(!called_ok(CQC_CB_DATA, &s, false, 3) && !called_ok(CQC_CB_DATA, &s, true, 3),
	      "control: called: a copy never made, or of another submission's pixels, is seen");
	s = missing, s.cb_px = 1;
	check(!called_ok(CQC_CB_DATA, &s, true, 3), "control: called: a draw missing under the flush is seen");
	s = missing;
	check(called_ok(CQC_ATOMIC, &s, false, 2) && !called_ok(CQC_ATOMIC, &right, false, 2),
	      "called: the pop's block puts the label back");
}

static int selftest(void)
{
	static uint32_t a[4096], b[4096];
	for (unsigned i = 0; i < 4096; i++)
		a[i] = b[i] = 0x5EED1234u;
	size_t first;
	check(diff_words(a, b, 4096, &first) == 0 && first == 4096, "equal outputs give no difference");
	b[4095] ^= 1u;
	check(diff_words(a, b, 4096, &first) == 1 && first == 4095, "control: one word changed, the last, is one "
	      "difference at 4095 (got first %zu)", first);
	for (unsigned i = 0; i < 4096; i++)
		b[i] = 0x5EED1235u;
	check(diff_words(a, b, 4096, &first) == 4096 && first == 0, "control: the value changed on one side is a "
	      "difference in every word");
	check(not_value(a, 4096, 0x5EED1234u) == 0, "an output of the value");
	a[17] = MARK;
	check(not_value(a, 4096, 0x5EED1234u) == 1, "control: one word left MARK is seen");
	uint64_t g[4] = { 100, 200, 300, 400 }, t[4] = { 150, 250, 350, 450 };
	const char *why = "";
	check(judge_ts(g, t, 1, &why) == 0, "four ordered copies pass (%s)", why);
	uint64_t one[4] = { 450, 0, 0, 0 };
	check(judge_ts(g, one, 1, &why) == 2, "control: four copies into one address fail at the second slot");
	uint64_t early[4] = { 150, 250, 290, 450 };
	check(judge_ts(g, early, 1, &why) == 3, "control: a copy before its release fails");
	uint64_t same[4] = { 150, 250, 250, 450 };
	check(judge_ts(g, same, 1, &why) == 3, "control: two equal copies fail (strictly increasing)");
	static uint32_t px[256 * 256];
	static const float clip[6] = { -0.5f, -0.5f, 0.5f, -0.5f, 0.0f, 0.5f };
	const struct ariel_color_target rt = { .width = 256, .height = 256, .pitch_bytes = 1024 };
	struct tri_ref tri;
	size_t in = 0, same_in;
	tri_ref_init(&tri, clip, 256, 256);
	for (unsigned y = 0; y < 256; y++)
		for (unsigned x = 0; x < 256; x++)
			px[y * 256 + x] = tri_ref_classify(&tri, x + 0.5, y + 0.5) == TRI_IN ? 7u : MARK;
	check(tri_wrong(px, &rt, &tri, 7u, MARK, &in) == 0 && in, "a target with the triangle");
	px[128 * 256 + 128] = MARK, px[0] = 7u;
	check(tri_wrong(px, &rt, &tri, 7u, MARK, &same_in) == 2, "control: a hole and a stray pixel are seen");
	selftest_called();
	printf("[selftest] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 3 : 0;
}

/* ---- the probe on the GPU ---- */

static uint8_t *g_base;
static struct ariel_cs g_cs[2];
static const char *const g_name[2] = { "fill (hand-written)", "fill_cl (LLVM)" };

/* loads blob i through the SDK's loader (its checks against the device), then copies the code with
 * its s_code_end padding into direct memory, where a title's code lies, and points the shader at it */
static int load(struct ariel_device *d, struct ariel_heap *h, unsigned i, const void *blob, size_t size)
{
	static uint32_t copy[16384];            /* 4-byte aligned for the parser */
	char err[256];
	if (size > sizeof copy)
		return printf("[fail] %s: blob of %zu bytes\n", g_name[i], size), -1;
	memcpy(copy, blob, size);
	uint64_t at = h->head;
	if (ariel_cs_load_blob(&g_cs[i], d, h, copy, size, err, sizeof err))
		return printf("[fail] %s: %s\n", g_name[i], err), -1;
	uint64_t bytes = h->head - at;
	if (bytes > 4096)
		return printf("[fail] %s: %" PRIu64 " bytes of code\n", g_name[i], bytes), -1;
	uint8_t *dst = g_base + OFF_CODE + i * 4096u;
	memcpy(dst, h->cpu + (g_cs[i].va - h->va), bytes);
	g_cs[i].va = (uint64_t)(uintptr_t)dst;
	printf("[probe] %s: %u bytes of code at %p, RSRC1 %#x RSRC2 %#x, %u user SGPRs, %u table entries\n", g_name[i],
	       g_cs[i].code_bytes, (void *)dst, g_cs[i].rsrc1, g_cs[i].rsrc2, g_cs[i].user_sgprs, g_cs[i].abi.num_user);
	return 0;
}

static void cb_init(struct cb *c, uint32_t off)
{
	memset(c, 0, sizeof *c);
	c->bottom = c->cursor_up = (uint32_t *)(void *)(g_base + off);
	c->top = c->cursor_down = c->bottom + CMD_DW;
}

static uint32_t cb_dw(const struct cb *c)
{
	return (uint32_t)(c->cursor_up - c->bottom);
}

/* a fill dispatch (cq_probe_cb.h), its argument block at direct-memory offset karg */
static bool dispatch(struct cb *c, unsigned s, uint64_t dst, uint32_t value, uint32_t wgs, uint32_t karg)
{
	return cqp_dispatch(c, &g_cs[s], dst, value, wgs, g_base + karg);
}

static volatile uint32_t *region(uint32_t off)
{
	return (volatile uint32_t *)(void *)(g_base + off);
}

static void submit(bool compute_first, struct cb *g, struct cb *c)
{
	struct agc_submit_packet pg = { g->bottom, cb_dw(g), 0, { 0 } }, pc = { c->bottom, cb_dw(c), 0, { 0 } };
	int rg, rc;
	if (compute_first)
		rc = sceAgcDriverSubmitAcb(QUEUE, &pc), rg = sceAgcDriverSubmitDcb(&pg);
	else
		rg = sceAgcDriverSubmitDcb(&pg), rc = sceAgcDriverSubmitAcb(QUEUE, &pc);
	check(!rg && !rc, "SubmitDcb %d, SubmitAcb %d", rg, rc);
	ariel_agc_submit_drain();
}

/* one round of part 1; the differences between R and C */
static size_t round1(unsigned s, uint32_t wgs, uint32_t value, bool control)
{
	size_t n = (size_t)wgs * WG, total = GUARD_DW * 2u + n;
	volatile uint32_t *r = region(OFF_R), *c = region(OFF_C);
	for (size_t i = 0; i < total; i++) {
		bool guard = i < GUARD_DW || i >= GUARD_DW + n;
		r[i] = c[i] = guard ? GUARD : MARK;
	}
	__sync_synchronize();
	struct cb g, k;
	cb_init(&g, OFF_GCMD);
	cb_init(&k, OFF_CCMD);
	uint64_t rd = (uint64_t)(uintptr_t)(r + GUARD_DW), cd = (uint64_t)(uintptr_t)(c + GUARD_DW);
	if (!dispatch(&g, s, rd, value, wgs, OFF_KARG) ||
	    !dispatch(&k, s, cd, control ? value ^ 1u : value, wgs, OFF_KARG + 64u)) {
		check(false, "%s: the argument block does not fit the shader's table", g_name[s]);
		return 0;
	}
	submit(false, &g, &k);
	size_t first, d = diff_words(r + GUARD_DW, c + GUARD_DW, n, &first);
	size_t rv = not_value(r + GUARD_DW, n, value);
	size_t gr = not_value(r, GUARD_DW, GUARD) + not_value(r + GUARD_DW + n, GUARD_DW, GUARD);
	size_t gc = not_value(c, GUARD_DW, GUARD) + not_value(c + GUARD_DW + n, GUARD_DW, GUARD);
	printf("[probe] %-20s %5u workgroups, value %#010x%s: graphics %zu words not the value; compute %zu of %zu "
	       "words differ%s; guards changed: graphics %zu, compute %zu\n", g_name[s], wgs, value,
	       control ? " (control: compute value ^ 1)" : "", rv, d, n, d ? "" : " (none)", gr, gc);
	if (d && d != n)
		printf("[probe]   first difference at word %zu: graphics %#x, compute %#x\n", first,
		       r[GUARD_DW + first], c[GUARD_DW + first]);
	check(rv == 0, "%s %u x %#x: the reference (graphics ring) is wrong in %zu words", g_name[s], wgs, value, rv);
	check(gr == 0 && gc == 0, "%s %u x %#x: guards changed (graphics %zu, compute %zu)", g_name[s], wgs, value,
	      gr, gc);
	if (!control)
		check(d == 0, "%s %u x %#x: the compute output differs from the graphics one in %zu words", g_name[s], wgs,
		      value, d);
	return d;
}

/* part 2; true when the judge passed */
static bool part2(bool control)
{
	volatile uint32_t *lab = region(OFF_LABEL);
	volatile uint64_t *gts = (volatile uint64_t *)(void *)(g_base + OFF_LABEL + 256u);
	volatile uint64_t *cts = (volatile uint64_t *)(void *)(g_base + OFF_LABEL + 512u);
	for (unsigned k = 0; k < 4; k++)
		lab[k * 16] = 0, gts[k * 8] = 0, cts[k * 8] = 0;
	__sync_synchronize();
	struct cb g, c;
	cb_init(&g, OFF_GCMD);
	cb_init(&c, OFF_CCMD);
	uint64_t scratch = (uint64_t)(uintptr_t)region(OFF_R + GUARD_DW * 4u);
	if (!cqp_waits(&g, &c, &g_cs[0], scratch, MAX_WGS, g_base + OFF_KARG + 128u, lab, gts, cts, control))
		return check(false, "part 2: the spacing dispatch"), false;
	submit(true, &g, &c);
	const char *why = "";
	int f = judge_ts(gts, cts, 8, &why);
	for (unsigned k = 0; k < 4; k++)
		printf("[probe] waits%s: release %u at %" PRIu64 ", copy %u at %" PRIu64 " (%+" PRId64 " ticks)\n",
		       control ? " (control: one address)" : "", k, gts[k * 8], k, cts[k * 8],
		       (int64_t)(cts[k * 8] - gts[k * 8]));
	if (f)
		printf("[probe] waits%s: slot %d: %s\n", control ? " (control)" : "", f, why);
	return f == 0;
}

/* part 3: one buffer of n cuts on `queue` (0 graphics) with shader s */
static void cuts(uint32_t queue, unsigned s, unsigned n)
{
	const uint32_t wgs = 64, value = 0x5EED0000u + n;
	const size_t words = (size_t)wgs * WG, total = GUARD_DW * 2u + words;
	volatile uint32_t *r[2] = { region(OFF_R), region(OFF_C) }, *lab = region(OFF_LABEL);
	for (unsigned k = 0; k < 2; k++)
		for (size_t i = 0; i < total; i++)
			r[k][i] = i < GUARD_DW || i >= GUARD_DW + words ? GUARD : MARK;
	lab[0] = 0;
	g_events = g_events_bad = 0;
	__sync_synchronize();
	struct cb c;
	cb_init(&c, queue ? OFF_CCMD : OFF_GCMD);
	if (!cqp_cuts(&c, &g_cs[s], (uint64_t)(uintptr_t)(r[0] + GUARD_DW), (uint64_t)(uintptr_t)(r[1] + GUARD_DW), value,
		      wgs, g_base + OFF_KARG, lab, n)) {
		check(false, "%s: the argument block does not fit the shader's table", g_name[s]);
		return;
	}
	struct agc_submit_packet p = { c.bottom, cb_dw(&c), 0, { 0 } };
	int rc = queue ? sceAgcDriverSubmitAcb(queue, &p) : sceAgcDriverSubmitDcb(&p);
	ariel_agc_submit_drain();
	size_t w0 = not_value(r[0] + GUARD_DW, words, value), w1 = not_value(r[1] + GUARD_DW, words, ~value), g = 0;
	for (unsigned k = 0; k < 2; k++)
		g += not_value(r[k], GUARD_DW, GUARD) + not_value(r[k] + GUARD_DW + words, GUARD_DW, GUARD);
	printf("[probe] cuts: %s, %s, %u releases: first fill %zu words wrong, second (its state set before the releases) "
	       "%zu, guards changed %zu, the release word %u, %u event(s), %u out of order\n",
	       queue ? "compute queue" : "graphics ring", g_name[s], n, w0, w1, g, lab[0], g_events, g_events_bad);
	check(!rc && !w0 && !w1 && !g && lab[0] == n && g_events == n && !g_events_bad, "cuts: %s, %u releases",
	      queue ? "compute queue" : "graphics ring", n);
	check(not_value(r[1] + GUARD_DW, words, value) == words, "control: the second output judged against the first "
	      "one's value is not a difference in every word");
}

/* the triangle's shaders, their code in direct memory, where a title's lies, with what follows it in the
 * heap (its padding) */
static bool tri_shaders(struct ariel_device *d, struct ariel_heap *h, struct ariel_gfx_device *g, struct ariel_vs *vs,
			struct ariel_ps *ps)
{
	char err[256] = "";
	if (ariel_gfx_device_init(g, d) ||
	    ariel_vs_load_blob(vs, d, h, ariel_sys_tri_vs, ariel_sys_tri_vs_size, err, sizeof err) ||
	    ariel_ps_load_blob(ps, d, h, ariel_sys_tri_fs, ariel_sys_tri_fs_size, err, sizeof err) ||
	    vs->abi.arg_bytes != 24 || ps->abi.arg_bytes != 16) {
		check(false, "draw: the triangle's shaders: %s", err);
		return false;
	}
	uint64_t *va[2] = { &vs->va, &ps->va };
	for (unsigned k = 0; k < 2; k++) {
		uint8_t *to = g_base + OFF_TRI + k * 4096u;
		const uint64_t from = *va[k] - h->va, left = h->head - from;
		memcpy(to, h->cpu + from, left < 4096u ? left : 4096u);
		*va[k] = (uint64_t)(uintptr_t)to;
	}
	return true;
}

/* the triangle and the two colors of tests/graphics/tri_test.c, exact in UNORM8, and part 4's decoy */
static const float clip[6] = { -0.5f, -0.5f, 0.5f, -0.5f, 0.0f, 0.5f };
static const float color[3][4] = { { 1.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 1.0f } };
static const uint32_t word[3] = { 0xFF0000FFu, 0x00FFFF00u, 0xFFFF0000u };

/* part 3, draw:N */
static void cuts_draw(struct ariel_device *d, struct ariel_heap *h, unsigned n)
{
	char err[256] = "";
	struct ariel_gfx_device g;
	struct ariel_vs vs;
	struct ariel_ps ps;
	struct ariel_color_target rt[2];
	struct tri_ref ref;
	if (!tri_shaders(d, h, &g, &vs, &ps))
		return;
	volatile uint32_t *r[2] = { region(OFF_R), region(OFF_C) }, *lab = region(OFF_LABEL);
	for (unsigned k = 0; k < 2; k++) {
		const struct ariel_color_target_desc desc = { .va = (uint64_t)(uintptr_t)(r[k] + GUARD_DW), .width = 256,
							      .height = 256, .format = ARIEL_COLOR_R8G8B8A8_UNORM };
		if (ariel_color_target_init(&rt[k], &desc, err, sizeof err)) {
			check(false, "draw: the target: %s", err);
			return;
		}
	}
	const size_t words = rt[0].size_bytes / 4u;
	for (unsigned k = 0; k < 2; k++)
		for (size_t i = 0; i < GUARD_DW * 2u + words; i++)
			r[k][i] = i < GUARD_DW || i >= GUARD_DW + words ? GUARD : MARK;
	lab[0] = 0;
	g_events = g_events_bad = 0;
	__sync_synchronize();
	uint32_t *b = (uint32_t *)(void *)(g_base + OFF_GCMD);
	const uint32_t dw = n < 8 ? 0 : cqp_draws(b, CMD_DW, &g, &vs, &ps, rt, clip, color, lab, n);
	if (!dw || tri_ref_init(&ref, clip, 256, 256)) {
		check(false, "draw: the buffer could not be written (N is 8 or more)");
		return;
	}
	struct agc_submit_packet p = { b, dw, 0, { 0 } };
	int rc = sceAgcDriverSubmitDcb(&p);
	ariel_agc_submit_drain();
	size_t bad[2], in[2], guards = 0, ctl_in;
	for (unsigned k = 0; k < 2; k++) {
		bad[k] = tri_wrong(r[k] + GUARD_DW, &rt[k], &ref, word[k], MARK, &in[k]);
		guards += not_value(r[k], GUARD_DW, GUARD) + not_value(r[k] + GUARD_DW + words, GUARD_DW, GUARD);
	}
	printf("[probe] cuts: graphics ring, two draws, %u releases, %u dwords: first target %zu pixels wrong, second %zu "
	       "(%zu inside each), guards changed %zu, the release word %u, %u event(s), %u out of order\n", n, dw, bad[0],
	       bad[1], in[1], guards, lab[0], g_events, g_events_bad);
	check(!rc && in[0] && !bad[0] && !bad[1] && !guards && lab[0] == n && g_events == n && !g_events_bad,
	      "cuts: two draws, %u releases", n);
	check(tri_wrong(r[1] + GUARD_DW, &rt[1], &ref, word[0], MARK, &ctl_in) >= ctl_in && ctl_in,
	      "control: the second target judged against the first one's color is not wrong in every inside pixel");
}

/* ---- part 4 ---- */

static const struct { const char *name; unsigned mask; } k_called[] = {
	{ "atomic", CQC_ATOMIC }, { "load-sh", CQC_LOAD_SH }, { "load-uc", CQC_LOAD_UC }, { "clear-state", CQC_CLEAR },
	{ "wait-mem", CQC_WAIT_MEM }, { "wait-cpu", CQC_WAIT_CPU }, { "load-cx", CQC_LOAD_CX }, { "gate", CQC_GATE },
	{ "gate-flip", CQC_GATE_FLIP }, { "pixel-pipe", CQC_PIXEL_PIPE }, { "cb-data", CQC_CB_DATA }, { "all", CQC_ALL },
};
#define N_CALLED (sizeof k_called / sizeof k_called[0])
#define CALLED_MIN 96u          /* 2 IBs a release and 3 more: past the kernel's 192 */
#define OWN_IBS    40u

/* the library's switch (agc_submit.c AGC_CALLED_PROBE): the packets of the case running, else none */
static unsigned g_let_in;
bool ariel_agc_called_probe(uint32_t op, uint32_t body)
{
	return cqp_called_op(__atomic_load_n(&g_let_in, __ATOMIC_RELAXED), op, body);
}

static uint64_t now_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

/* libSceVideoOut's part of a rendering wait, with no display: the submission's worker is the only caller of
 * the flip and of the question; the main thread reads after the drain. A buffer is on the screen from the
 * worker's first question for CPU_DELAY_NS, buffer 3 also until the flip that takes it off was carried out.
 * The array behind the gate is written just before the answer that opens it */
static struct {
	const struct cqp_called *p;     /* NULL: no gate in the buffer, no port */
	bool on;                        /* the gates let into a called IB (agc_submit.c AGC_CALLED_PROBE) */
	unsigned flips, flips_bad;
	uint64_t from[2], opened[2];
} g_vo;
bool ariel_agc_called_gate(void)
{
	return __atomic_load_n(&g_vo.on, __ATOMIC_ACQUIRE);
}
int ariel_videoout_is_open(int handle)
{
	return g_vo.p && handle == (int)CQC_PORT;
}
int ariel_videoout_submit_flip_gpu(int handle, int index, int mode, int64_t arg, uint32_t gpu_ns, uint32_t extra_ns,
				   uint32_t gpu_flags)
{
	if (!ariel_videoout_is_open(handle))
		return -1;
	g_vo.flips++;
	/* its place: behind the events of the releases before it */
	g_vo.flips_bad += index != 0 || mode != (int)CQC_FLIP_MODE || arg != CQC_FLIP_ARG ||
			  g_events != CQC_FLIP_RUN * (g_vo.p->n / CQC_STEPS);
	return 0;
}
int ariel_videoout_buffer_busy(int handle, int index)
{
	const unsigned g = (unsigned)index - CQC_GATE_BUFFER(0);
	if (!ariel_videoout_is_open(handle) || g > 1u)
		return 0;
	const uint64_t now = now_ns();
	if (!g_vo.from[g])
		g_vo.from[g] = now;
	if (now - g_vo.from[g] < CPU_DELAY_NS || (g && !g_vo.flips))
		return 1;
	cqp_gate_pairs(g_vo.p, g, g_vo.p->value);
	__sync_synchronize();
	g_vo.opened[g] = now;
	return 0;
}

/* the page of the waits at its own address, uncached for the GPU: the same BO mapped over itself (linux
 * amdgpu_drm.h AMDGPU_VA_OP_REPLACE, AMDGPU_VM_MTYPE_UC; libdrm amdgpu_bo_va_op_raw) */
static bool uncached(struct ariel_device *d, uint32_t off, uint32_t len)
{
	amdgpu_bo_handle bo;
	uint64_t at, va = (uint64_t)(uintptr_t)(g_base + off);
	int r = ariel_direct_bo_at(va, len, &bo, &at);
	if (!r)
		r = amdgpu_bo_va_op_raw(d->dev, bo, at, len, va, AMDGPU_VM_PAGE_READABLE | AMDGPU_VM_PAGE_WRITEABLE |
					AMDGPU_VM_PAGE_EXECUTABLE | AMDGPU_VM_MTYPE_UC, AMDGPU_VA_OP_REPLACE);
	if (r)
		printf("[fail] the waits' page could not be mapped uncached (%d)\n", r);
	return !r;
}

/* one submission of p; false when anything in it is not what it must be */
static bool called_one(struct ariel_device *d, struct cqp_called *p, const char *name, const char *how)
{
	static struct tri_ref ref;
	const size_t words = (size_t)p->wgs * WG, px = p->rt[0].size_bytes / 4u;
	volatile uint32_t *r[N_OUT];
	const int bad = g_bad;
	for (unsigned k = 0; k < N_OUT; k++) {
		const size_t n = k < CQC_FILLS ? words : px;
		r[k] = region(OFF_OUT(k));
		for (size_t i = 0; i < GUARD_DW * 2u + n; i++)
			r[k][i] = i < GUARD_DW || i >= GUARD_DW + n ? GUARD : MARK;
	}
	for (unsigned k = 0; k < 3; k++)
		p->wait[k] = 0;
	for (unsigned k = 0; k < CQC_CLOCKS; k++)
		p->clock[k] = 0;
	for (unsigned k = 0; k < 4; k++)
		p->slot[k] = 0;
	for (unsigned k = 0; k < 2; k++)
		cqp_area(p->area[k]);
	volatile uint32_t *const copy = region(OFF_COPY) + GUARD_DW;
	for (size_t i = 0; i < GUARD_DW * 2u + CQC_CB_WORDS * 2u; i++)  /* ~MARK: a copy never made */
		copy[(ptrdiff_t)i - (ptrdiff_t)GUARD_DW] = i < GUARD_DW || i >= GUARD_DW + CQC_CB_WORDS * 2u ? GUARD : ~MARK;
	p->lab[0] = 0;
	memset(&g_vo, 0, sizeof g_vo);
	g_vo.p = p->mask & (CQC_GATE | CQC_GATE_FLIP) ? p : NULL;
	__atomic_store_n(&g_vo.on, g_vo.p && !p->control, __ATOMIC_RELEASE);
	g_events = g_events_bad = 0;
	__atomic_store_n(&g_let_in, p->control ? p->mask & CQC_CLEAR ? CQC_ATOMIC : 0u : p->mask, __ATOMIC_RELAXED);
	__sync_synchronize();
	uint32_t *b = (uint32_t *)(void *)(g_base + OFF_GCMD);
	const uint32_t dw = cqp_called(b, CMD_DW, p);
	if (!dw || tri_ref_init(&ref, clip, 256, 256)) {
		check(false, "called %s: the buffer could not be written", name);
		return false;
	}
	printf("[probe] called %s, %s: %u releases, %u dwords, handed over\n", name, how, p->n, dw);
	fflush(stdout);
	struct agc_submit_packet k = { b, dw, 0, { 0 } };
	struct seen s = { .words = words };
	int rc = sceAgcDriverSubmitDcb(&k);
	if (p->mask & CQC_WAIT_CPU) {
		/* the release before the wait is seen: the GPU is at the wait, or about to be. A buffer that does
		 * not get there ends in the worker's own 2 s stop */
		const unsigned want = CQC_CPU_RUN * (p->n / CQC_STEPS) + 1u;
		const uint64_t from = now_ns();
		while (__atomic_load_n(&g_events, __ATOMIC_ACQUIRE) < want && now_ns() - from < 5000000000ull)
			nanosleep(&(struct timespec){ 0, 20000 }, NULL);
		const uint64_t at = now_ns();
		nanosleep(&(struct timespec){ 0, CPU_DELAY_NS }, NULL);
		s.delay_ns = now_ns() - at;
		p->wait[2] = 1;
		__sync_synchronize();
	}
	ariel_agc_submit_drain();
	size_t guards = not_value(copy - GUARD_DW, GUARD_DW, GUARD) + not_value(copy + CQC_CB_WORDS * 2u, GUARD_DW, GUARD);
	for (unsigned i = 0; i < N_OUT; i++)
		guards += not_value(r[i], GUARD_DW, GUARD) +
			  not_value(r[i] + GUARD_DW + (i < CQC_FILLS ? words : px), GUARD_DW, GUARD);
	s.fill[0] = not_value(r[0] + GUARD_DW, words, p->value);
	s.fill[1] = not_value(r[1] + GUARD_DW, words, ~p->value);
	s.decoy = not_value(r[2] + GUARD_DW, words, MARK);
	for (unsigned i = 0; i < 8; i++) {      /* targets 1, 3, 7 and the pushed one take the second color */
		const unsigned at = p->swap && (i == 4u || i == 5u) ? 9u - i : i;
		s.px[i] = tri_wrong(r[CQC_FILLS + at] + GUARD_DW, &p->rt[at], &ref, word[i == 1 || i == 3 || i == 4 || i == 7],
				    MARK, &s.in);
	}
	s.cx_decoy = not_value(r[CQC_FILLS + 8u] + GUARD_DW, px, MARK);
	for (unsigned i = 0; i < 2; i++)
		s.counted[i] = pps_check(p->area[i], (uint64_t)k_cqc_rect[i].w * k_cqc_rect[i].h, &s.query[i]);
	const unsigned row = p->rt[8].pitch_bytes / 4u;
	for (size_t i = 0; i < px; i++) {
		uint32_t want = MARK;
		for (unsigned q = 0; q < 2; q++)
			if (i % row - k_cqc_rect[q].x < k_cqc_rect[q].w && i / row - k_cqc_rect[q].y < k_cqc_rect[q].h)
				want = word[q];
		s.query_px += r[CQC_FILLS + 8u][GUARD_DW + i] != want;
		s.cb_px += r[CQC_FILLS + 8u][GUARD_DW + i] != (i / row - CQC_CB_Y < CQC_CB_ROWS ? word[p->tint] : MARK);
	}
	for (unsigned i = 0; i < 2; i++) {
		s.cb_new[i] = CQC_CB_WORDS - not_value(copy + i * CQC_CB_WORDS, CQC_CB_WORDS, word[p->tint]);
		s.cb_old[i] = CQC_CB_WORDS - not_value(copy + i * CQC_CB_WORDS, CQC_CB_WORDS, MARK);
	}
	for (unsigned i = 0; i < 4; i++)
		s.slot[i] = p->slot[i];
	for (unsigned g = 0; g < 2; g++) {
		const uint64_t *k = (const uint64_t *)(uintptr_t)p->clock + (g ? CQC_T4 : CQC_T3);
		s.gate[g].late = not_value(r[3u + g] + GUARD_DW, words, p->value);
		s.gate[g].early = not_value(r[3u + g] + GUARD_DW, words, p->value ^ 1u);
		s.gate[g].held_ns = k[1] > k[0] ? ariel_gpu_ticks_to_ns(d, k[1] - k[0]) : 0;
		s.gate[g].delay_ns = g_vo.opened[g] - g_vo.from[g];
	}
	s.flips = g_vo.flips, s.flips_bad = g_vo.flips_bad;
	for (unsigned i = 0; i < 2; i++)
		s.label[i] = ariel_agc_ctx.label_cpu[i];
	for (unsigned i = 0; i < CQC_CLOCKS; i++)
		s.clock[i] = p->clock[i];
	s.held_ns = s.clock[CQC_T2B] > s.clock[CQC_T2] ? ariel_gpu_ticks_to_ns(d, s.clock[CQC_T2B] - s.clock[CQC_T2]) : 0;
	const uint64_t *t = s.clock;
	if (p->mask & CQC_ATOMIC)
		printf("[probe]   atomic: the label {%u, %u}; as the CP read it right behind the packet {%u, %u}, in a later run "
		       "{%u, %u}\n", s.label[0], s.label[1], s.slot[0], s.slot[1], s.slot[2], s.slot[3]);
	if (p->mask & CQC_LOAD_SH)
		printf("[probe]   load-sh: fills %zu and %zu words wrong of %zu, the decoy's written %zu; draws %zu and %zu pixels "
		       "wrong of %zu inside\n", s.fill[0], s.fill[1], words, s.decoy, s.px[0], s.px[1], s.in);
	if (p->mask & CQC_LOAD_UC)
		printf("[probe]   load-uc: draws %zu and %zu pixels wrong of %zu inside\n", s.px[2], s.px[3], s.in);
	if (p->mask & CQC_CLEAR)
		printf("[probe]   clear-state: target %u pushed: the draw after the pop %zu pixels wrong, the one after the push "
		       "%zu, of %zu inside\n", 4u + p->swap, s.px[4], s.px[5], s.in);
	if (p->mask & CQC_WAIT_MEM)
		for (unsigned i = 0; i < 6; i += 3)
			printf("[probe]   wait-mem, the write in %s run: from it, the clock before the wait %+" PRId64 " ticks, "
			       "after it %+" PRId64 "\n", i ? "an earlier" : "the same", (int64_t)(t[i + 1] - t[i]),
			       (int64_t)(t[i + 2] - t[i]));
	if (p->mask & CQC_WAIT_CPU)
		printf("[probe]   wait-cpu: the GPU held %" PRIu64 " us, the CPU wrote after %" PRIu64 " us\n",
		       s.held_ns / 1000u, s.delay_ns / 1000u);
	if (p->mask & CQC_LOAD_CX)
		printf("[probe]   load-cx: draws %zu and %zu pixels wrong of %zu inside, the decoy's written %zu\n", s.px[6],
		       s.px[7], s.in, s.cx_decoy);
	for (unsigned g = 0; g < 2; g++)
		if (p->mask & (g ? CQC_GATE_FLIP : CQC_GATE))
			printf("[probe]   %s: the GPU held %" PRIu64 " us, opened after %" PRIu64 " us; the fill behind it %zu words not "
			       "the value written at the opening, %zu not the one before it, of %zu; %u flip(s), %u out of place\n",
			       g ? "gate-flip" : "gate", s.gate[g].held_ns / 1000u, s.gate[g].delay_ns / 1000u, s.gate[g].late,
			       s.gate[g].early, words, s.flips, s.flips_bad);
	for (unsigned i = 0; i < 2 && (p->mask & CQC_PIXEL_PIPE); i++)
		printf("[probe]   pixel-pipe, begin and end in %s: %u of %u words written, %" PRIu64 " samples counted of %u drawn, "
		       "guards %u changed: %s; %zu pixels wrong\n", i ? "runs of their own" : "the draw's run", s.query[i].nready,
		       PPS_WORDS, s.query[i].sum, k_cqc_rect[i].w * k_cqc_rect[i].h, s.query[i].guard_bad,
		       k_pps_verdict[s.counted[i]], s.query_px);
	if (p->mask & CQC_CB_DATA)
		printf("[probe]   cb-data: the target copied at the end of pipe: %zu pixels drawn, %zu old, of %u; at the title's "
		       "PS_DONE label (not judged): %zu drawn, %zu old; the target at the end %zu pixels wrong\n", s.cb_new[1],
		       s.cb_old[1], CQC_CB_WORDS, s.cb_new[0], s.cb_old[0], s.cb_px);
	check(!rc && !guards && p->lab[0] == p->n && g_events == p->n && !g_events_bad,
	      "called %s, %s: SubmitDcb %d, %zu guards changed, the release word %u, %u event(s), %u out of order", name, how,
	      rc, guards, p->lab[0], g_events, g_events_bad);
	for (unsigned i = 0; i + 1u < N_CALLED; i++)
		if (p->mask & k_called[i].mask)
			check(called_ok(k_called[i].mask, &s, p->control, p->op), "called %s, %s: %s: %s", name, how, k_called[i].name,
			      p->control ? "not what an ignored packet leaves" : "the packet did not do its work");
	return g_bad == bad;
}

static void called(struct ariel_device *d, struct ariel_heap *h, const char *name, unsigned mask, unsigned n)
{
	struct ariel_gfx_device g;
	struct ariel_vs vs;
	struct ariel_ps ps;
	static struct ariel_color_target rt[CQC_TARGETS];
	char err[256] = "";
	if (sceAgcInit(7) || !uncached(d, OFF_UC, UC_LEN) || !tri_shaders(d, h, &g, &vs, &ps)) {
		check(false, "called: the setup");
		return;
	}
	for (unsigned k = 0; k < CQC_TARGETS; k++) {
		const struct ariel_color_target_desc desc = { .va = (uint64_t)(uintptr_t)(region(OFF_OUT(CQC_FILLS + k)) + GUARD_DW),
							      .width = 256, .height = 256, .format = ARIEL_COLOR_R8G8B8A8_UNORM };
		if (ariel_color_target_init(&rt[k], &desc, err, sizeof err)) {
			check(false, "called: the target: %s", err);
			return;
		}
	}
	/* 16 results a dump: as many as the BC-250's backends (pixel_pipe_stat.h PPS_RBS) */
	static struct ariel_depth_target dt;
	uint64_t zsize;
	uint32_t zalign;
	struct ariel_depth_target_desc zd = { .width = 256, .height = 256, .format = ARIEL_DEPTH_D32_FLOAT,
					      .htile = ARIEL_HTILE_NONE };
	if (d->info.enabled_rb_pipes_mask != (1u << PPS_RBS) - 1u ||
	    ariel_depth_target_layout(zd.format, zd.width, zd.height, &zsize, &zalign)) {
		check(false, "called: the depth target, or not 16 render backends");
		return;
	}
	zd.va = ((uint64_t)(uintptr_t)(g_base + OFF_DEPTH) + zalign - 1u) & ~(uint64_t)(zalign - 1u);
	if (zd.va + zsize > (uint64_t)(uintptr_t)(g_base + DIRECT_LEN) || ariel_depth_target_init(&dt, &zd, err, sizeof err)) {
		check(false, "called: the depth target: %s", err);
		return;
	}
	struct cqp_called p = { .mask = mask, .n = n, .op = 3, .control = true, .g = &g, .vs = &vs, .ps = &ps, .cs = &g_cs[0],
				.rt = rt, .clip = clip, .color = color, .scratch = (uint64_t)(uintptr_t)(g_base + OFF_LONG),
				.value = 0x5EED0000u + n, .wgs = 64, .long_wgs = MAX_WGS, .karg = g_base + OFF_KARG,
				.pairs = (uint32_t *)(void *)(g_base + OFF_PAIRS),
				.wait = (volatile uint64_t *)(void *)(g_base + OFF_UC),
				.clock = (volatile uint64_t *)(void *)(g_base + OFF_UC + 256u), .lab = region(OFF_LABEL),
				.copy = (uint64_t)(uintptr_t)(region(OFF_COPY) + GUARD_DW), .dt = &dt, .area = { (uint32_t *)(void *)(g_base + OFF_QUERY),
						     (uint32_t *)(void *)(g_base + OFF_QUERY + PPS_AREA_BYTES) },
				.slot = region(OFF_UC + 512u), .gate_pairs = (uint32_t *)(void *)(g_base + OFF_UC + 1024u) };
	for (unsigned k = 0; k < CQC_FILLS; k++)
		p.out[k] = (uint64_t)(uintptr_t)(region(OFF_OUT(k)) + GUARD_DW);
	if (!called_one(d, &p, name, "control (NOPs in the packets' place)"))
		return;
	for (unsigned k = 0; k < 2; k++) {      /* a wrong result: no further submission */
		const char *how = k ? "called" : "own IBs";
		/* the target pushed: 5, then 4 (and 4 at the end of a run of this program before this one) */
		p.mask = mask, p.op = 3, p.control = false, p.n = k ? n : OWN_IBS, p.swap = !k, p.tint = 1u + k;
		if (!called_one(d, &p, name, how))
			return;
		if (!(mask & CQC_ATOMIC))
			continue;
		p.mask = CQC_ATOMIC, p.op = 2;
		if (!called_one(d, &p, "atomic, the pop's block", how))
			return;
	}
}

int main(int argc, char **argv)
{
	static const struct option lo[] = { { "selftest", no_argument, 0, 's' }, { "cuts", required_argument, 0, 'c' },
					    { 0, 0, 0, 0 } };
	int o;
	bool self = false, bad = false;
	char where[16] = "";
	unsigned cuts_n = 0, called_k = N_CALLED;
	while ((o = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		if (o == 's')
			self = true;
		else if (o == 'c' && !strncmp(optarg, "called:", 7)) {
			bad |= sscanf(optarg + 7, "%15[a-z-]:%u", where, &cuts_n) != 2 || cuts_n < CALLED_MIN || cuts_n > 1000u;
			for (called_k = 0; called_k < N_CALLED && strcmp(where, k_called[called_k].name); called_k++)
				;
			bad |= called_k == N_CALLED;
		} else if (o == 'c')
			/* the command buffer holds CMD_DW dwords, a release 8 */
			bad |= sscanf(optarg, "%15[a-z]:%u", where, &cuts_n) != 2 || !cuts_n || cuts_n > 1800u ||
			       (strcmp(where, "graphics") && strcmp(where, "compute") && strcmp(where, "draw"));
		else
			bad = true;
	}
	if (bad || optind != argc) {
		printf("usage: %s [--selftest | --cuts graphics:N|compute:N|draw:N (N 1 to 1800) | --cuts called:atomic|load-sh|"
		       "load-uc|clear-state|wait-mem|wait-cpu|load-cx|gate|gate-flip|pixel-pipe|cb-data|all:N (N 96 to 1000)]\n", argv[0]);
		return 1;
	}
	if (self)
		return selftest();
	printf("[probe] the path under test: 1B, a context of the queue's own on compute ring 0\n");
	static struct ariel_device dev;
	if (ariel_device_open(&dev, NULL, true) || ariel_memory_init(&dev))
		return 1;
	g_ariel.dev = &dev;
	int64_t phys = -1;
	void *m = NULL;
	if (sceKernelAllocateMainDirectMemory(DIRECT_LEN, 0, 12, &phys) ||
	    sceKernelMapDirectMemory(&m, DIRECT_LEN, 0x33, 0, phys, 0)) {
		printf("[fail] no direct memory\n");
		return 1;
	}
	g_base = m;
	static struct ariel_heap load_heap;
	if (ariel_heap_create_va32(&dev, &load_heap, "cq-probe-load", ARIEL_HEAP_GTT_UPLOAD, 1u << 20, true) ||
	    load(&dev, &load_heap, 0, cq_probe_fill, cq_probe_fill_size) ||
	    load(&dev, &load_heap, 1, cq_probe_fill_cl, cq_probe_fill_cl_size))
		return 1;

	if (called_k < N_CALLED) {
		called(&dev, &load_heap, where, k_called[called_k].mask, cuts_n);
		printf("[probe] cuts called:%s:%u: %d checks, %d bad\n", where, cuts_n, g_checks, g_bad);
		return g_bad ? 3 : 0;
	}
	if (cuts_n) {
		if (!strcmp(where, "draw"))
			cuts_draw(&dev, &load_heap, cuts_n);
		else
			for (unsigned k = 0; k < 2 && !g_bad; k++)      /* a wrong result: no further submission */
				cuts(!strcmp(where, "compute") ? QUEUE : 0u, k, cuts_n);
		printf("[probe] cuts %s:%u: %d checks, %d bad\n", where, cuts_n, g_checks, g_bad);
		return g_bad ? 3 : 0;
	}

	static const uint32_t sizes[3] = { 1, 64, MAX_WGS };
	static const uint32_t values[5] = { 0x00000000u, 0x00000001u, 0x80000000u, 0xFFFFFFFFu, 0x5EED1234u };
	for (unsigned s = 0; s < 2; s++)
		for (unsigned z = 0; z < 3; z++)
			for (unsigned v = 0; v < 5; v++)
				round1(s, sizes[z], values[v], false);
	size_t n = (size_t)64 * WG, d = round1(0, 64, 0x5EED1234u, true);
	g_checks++;
	if (d == n) {
		printf("[probe] control: the value changed on the compute side only is a difference in all %zu words: the "
		       "comparison sees a changed argument\n", n);
	} else {
		printf("[bad] control: %zu of %zu words differ\n", d, n);
		g_bad++;
	}

	bool ok = part2(false);
	check(ok, "part 2: the four copies do not follow their releases");
	bool ctl = part2(true);
	g_checks++;
	if (!ctl) {
		printf("[probe] control: four copies into one address fail the judge: it sees the slots\n");
	} else {
		printf("[bad] control: four copies into one address passed the judge\n");
		g_bad++;
	}

	printf("[probe] 1B: %d checks, %d bad. Judged: fill and fill_cl at 1, 64, 16384 workgroups x 5 values, and the "
	       "wait / copy order of four labels; not the compute queue in general\n",
	       g_checks, g_bad);
	return g_bad ? 3 : 0;
}
