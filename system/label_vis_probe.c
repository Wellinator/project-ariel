// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board probe: does a GPU WRITE_DATA through the GL2 (dst_sel TC_L2), made by a
 * graphics job that is still running, reach a CPU read of the label? And does a job on another
 * queue make it reach it? (TODO/part3-title-f.md, "The cross-queue wait of the twelfth run";
 * tests/plans/system-labelvis.tests, one case per run, mode gfx-ok.)
 *
 *   label_vis_probe CASE [-n N]   one case on the GPU, N iterations (default 20, at most 64)
 *   label_vis_probe --selftest    the packet words and the judge with their controls (no GPU)
 *
 * Why. Title F's twelfth run (private/games/titleF-logs/run-20261207-twelfth.log) froze: graphics
 * buffer #186 wrote 0x63 to the label 0x203240a2e0 with sceAgcDcbWriteData(.., dst 0x4, policy 0,
 * .., 2 dwords, increment 0, writeConfirm 1) and then waited on the GPU for compute queue 0x20's
 * buffer #1, whose opening wait on that label Ariel carries on the CPU (W-A,
 * sdk/PROPOSAL-compute-queue/amendment-2.md; agc_submit.c hold_poll / wait_now, plain loads every
 * 50 us). The CPU kept reading the old value. The hypothesis: the write sits dirty in the GL2 (title
 * memory is mapped with no MTYPE flag, which Linux v6.18 gmc_v10_0.c:503-507 makes MTYPE_NC, cached
 * by the GL2; research/label-visibility-to-the-cpu.md) until the job's end-of-job fence writes the
 * GL2 back (gfx_v10_0.c:8712-8733 gfx_v10_0_ring_emit_fence: RELEASE_MEM GCR_SEQ | GL2_WB | GLM_WB |
 * GLM_INV), which never comes while the job waits. Amendment 2's facts table lists that as "Not
 * observed".
 *
 * The packets (each field from a source; Ariel's own writers, the way a title writes them):
 *   - the title's write: sceAgcDcbWriteData(dst 0x4, policy 0, label, {0x63, 0}, 2, 0, 1), dword 1
 *     0x00100200 as agc_cb.c:704-716 decodes it: dst bit 0 -> ENGINE_SEL (bits 30-31, 0 ME), dst
 *     bits 1-4 -> DST_SEL (bits 8-11) = 2 TC_L2, ADDR_INCR bit 16 = 0 (increment), WR_CONFIRM bit 20
 *     = 1, CACHE_POLICY bits 25-26 = 0 LRU (Linux v6.18 nvd.h:106-121, 126-129, 139-142, 156-159:
 *     PACKET3_WRITE_DATA__DST_SEL__TC_L2 2, __MEMORY 5, __CACHE_POLICY__LRU 0 / __BYPASS 3).
 *   - controls' writes: dst 0xa (DST_SEL 5, memory, nvd.h:142; what Mesa's ac_emit_cp_write_data_imm
 *     writes, V_371_MEMORY with WR_CONFIRM) with policy 0 (`mem`) or 3 BYPASS (`bypass`).
 *   - the gate: WAIT_REG_MEM function 5 (>=, Mesa sid.h WAIT_REG_MEM_GREATER_OR_EQUAL), memory
 *     space, reference 1, mask all ones, ME, policy 0, as vm_unmap_probe.c and Ariel's gate wait.
 *   - the write-back: sceAgcAcbAcquireMem(gcr 0x8030, base 0, size 0xffffffffff00, 400 cycles),
 *     words [ACQUIRE_MEM, 0, 0xffffffff, 0xff, 0, 0, 0xA, 0x8030]: Mesa 26.2.6
 *     ac_cmdbuf_cp.c:402-427 ac_emit_cp_acquire_mem, its GFX10 non-GFX-IP form (engine flag 0,
 *     COHER_SIZE 0xffffffff, COHER_SIZE_HI 0xff, base 0, POLL_INTERVAL 0xA), GCR_CNTL as RADV's
 *     gfx10 cache flush writes it for RADV_CMD_FLAG_WB_L2 (radv_cs.c:72-85: GL2_WB alone, "GLM
 *     doesn't support WB alone", so GLM_WB | GLM_INV): GL2_WB bit 15, GLM_WB bit 4, GLM_INV bit 5
 *     (amdgfxregs.h S_587_*, Linux nvd.h:472-473, 488 PACKET3_ACQUIRE_MEM_GCR_CNTL_*). GL2_RANGE 0
 *     (all), SEQ 0.
 *   - the SET_SH_REG of COMPUTE_USER_DATA_0..1 = 0 first: it ends the buffer's opening (agc_submit.c
 *     keeps_opening), so the gate stays on the GPU after the write, as title F's wait did (W2-a),
 *     the shape of vm_unmap_probe.c.
 *
 * Note (read, not measured): every compute job Ariel submits opens with its compute preamble, an
 * ACQUIRE_MEM over all memory with GL2_WB | GL2_INV and the rest (agc_submit_gpu.c:606,
 * ARIEL_GCR_ACQUIRE_ALL, cmdbuf.h), and ends with the kernel's fence (GL2_WB, gfx_v10_0.c:9915 on the
 * compute ring). So `l2job`, a compute job with no flush of its own, is a write-back too; `l2wb`
 * adds the title-side ACQUIRE_MEM. The kernel's emit_mem_sync is not emitted for Ariel's IBs
 * (amdgpu_ib.c:211: only with AMDGPU_IB_FLAG_EMIT_MEM_SYNC, which Ariel does not set).
 *
 * Cases (one per run):
 *   l2      the suspect: the title's write to a label in title memory (NC), then the gate. The CPU
 *           polls the label up to 200 ms at 50 us steps (hold_poll's step). Pre-registered: HIDDEN.
 *   l2wb    as l2; 20 ms into the poll the CPU hands compute queue 0x20 a buffer: ACQUIRE_MEM
 *           GL2_WB, then WRITE_DATA C = 1 (a UC label). Pre-registered: VISIBLE after the hand-over.
 *   l2job   as l2wb with no ACQUIRE_MEM in the compute buffer (WRITE_DATA C only).
 *   uc      CONTROL: the title's packet to a label with the gate labels' UC mapping: must be VISIBLE
 *           in every iteration (the probe sees a write a waiting job made).
 *   mem     dst_sel 5 (memory), policy 0, NC label, then the gate. Measured, not pre-registered.
 *   bypass  dst_sel 5, policy 3 BYPASS, NC label, then the gate. Measured, not pre-registered.
 *   end     CONTROL: the title's write, no gate: the job ends; the label must be VISIBLE once the
 *           job's fence is reached (after the drain) in every iteration.
 *   l2vm    as l2; 20 ms into the poll the CPU hands amendment 3's write-back job (its IB made by
 *           agc_submit_gpu.c ariel_agc_wb_build: ariel_cmd_acquire_mem_all with GCR_CNTL GL2_WB |
 *           GLM_WB | GLM_INV, 0x8030, padded) to COMPUTE ring 0 from a second VM: the render node
 *           opened again (a DRM file of its own, so a VM of its own: the kernel makes one per open
 *           file, Linux v6.18 amdgpu_kms.c amdgpu_driver_open_kms, amdgpu_vm_init; read, not
 *           measured here), its own amdgpu_device_handle (libdrm 2.4.124 amdgpu_device.c:
 *           283-289 amdgpu_device_initialize2 with deduplicate_device false; :172-174 a handle of
 *           the same node reused only when deduplicating; :220 its own dup of the new fd), its own
 *           context and its own IB in a GTT heap of its own (VM_ALWAYS_VALID in that VM, no BO
 *           list): no BO shared with the writer. Its fence is looked at without blocking at each
 *           poll step.
 *           Pre-registered (inference: the GL2 is one per device, a write-back is not per VM):
 *           VISIBLE after the hand-over, its fence seen before the open.
 *   l2vmblk as l2vm, and at S seen the title-side VM gets an extra job that is blocked: a small
 *           graphics IB (WRITE_DATA X = 1) handed over through Ariel's own graphics context
 *           behind the waiting job (agc_gpu_ops submit; jobs of one context on one ring run in
 *           order), then a compute job in the title's VM on a context of its own (WRITE_DATA B = 1,
 *           COMPUTE ring 0) whose submission depends on that graphics IB's fence (libdrm 2.4.124
 *           amdgpu.h:358-367 amdgpu_cs_request.dependencies, "need to be met before execution
 *           can start"). Checked, not assumed: B must read 0 at the open and 1 after it (else the
 *           iteration is INVALID). Pre-registered (inference): as l2vm, the second VM's job not
 *           held by the first VM's blocked job. Its reach: the scheduler does not hold one
 *           entity's job behind another entity's unmet dependency; not a shared ring (B is held in
 *           the scheduler and never reaches a ring, and the kernel may give each context's compute
 *           entity a different compute ring), and not amendment 3's "To decide" case 4 (a
 *           write-back behind another queue's wait on the GPU). What it does not reproduce: a
 *           dependency of the title VM's own page tables or BO moves (vm->last_update), the
 *           mechanism inferred for run screen2 (sdk/PROPOSAL-compute-queue/amendment-3.md, "Run
 *           screen2"); no source here makes one on demand without a memory change, and the
 *           kernel's 0003 patch changed the one vm_unmap_probe.c used.
 * Every iteration then opens the gate (the CPU writes G = 1), waits for E (the job's last write) and
 * for both queues (ariel_agc_submit_drain) and reads the label again: it must hold 0x63 (else the
 * write was lost: INVALID). Each iteration has its own label, 256 bytes apart (its own GL2 line).
 *
 * Labels the CPU polls for progress (S: the CP passed the write; G: the gate; C: compute ran; E:
 * graphics ended) and the `uc` targets lie in a 64 KiB direct block whose GPU mapping is made again
 * with AMDGPU_VM_MTYPE_UC on the same BO, offset and VA (vm_unmap_probe.c labels_uc, whose warm-up
 * the board passed; the gate BO's flags, agc_submit_gpu.c:121-134): the CP sees the CPU's write of
 * G there (docs/BOARD-FACTS/hardware-ngg-cp-shaders.md, 2026-11-08). The `l2`, `mem`, `bypass`,
 * `end` targets are in a direct block mapped as a title's (flags 0: NC).
 *
 * Safety (the board froze on 2026-12-07 with a job left at a WAIT_REG_MEM nobody satisfied):
 *   - the only GPU wait is on G, a UC label the CP is known to see; no draw, no dispatch, no
 *     shader, no CONTEXT_CONTROL, no tessellation;
 *   - G is closed at most ~200 ms per iteration; the CPU opens it on every path: the iteration's
 *     own open; ariel_stop (the walk's or the submission's 2 s stop) writes it first; a watchdog
 *     thread opens it after 1.5 s closed (under Ariel's 2 s stop and the kernel's 10 s timeout);
 *     signal handlers (INT, TERM, HUP, QUIT, SEGV, BUS, FPE, ILL, ABRT, PIPE) and atexit open it;
 *   - a warm-up hands over the gate shape and opens it at once before the timed part: if the CP
 *     does not see the open, the run stops there.
 *   - l2vm, l2vmblk: every job the probe hands over itself (the second VM's write-back, the
 *     blocked pair) is waited for (its fence, up to 1 s) after the open and the drain of every
 *     iteration; one not finished is a [bad] line and the run stops there, the gate open. The
 *     blocked compute job waits only on the graphics IB behind the gate, never on the GPU at a
 *     WAIT_REG_MEM, so it ends when the gate opens.
 *   Not covered: SIGKILL (the runner's timeout, 60 s, far above the run's ~6 s): the kernel's ring
 *   timeout would then reset the ring.
 *
 * Exit: 0 the case measured (for the controls: and gave VISIBLE every time); 1 setup or usage;
 * 3 a check failed (an iteration could not judge: S not seen, the gate not holding, compute not run
 * while graphics waited, the write lost; a control not VISIBLE; the watchdog fired); 7 a stop by name.
 */
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <inttypes.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "ariel/compute.h"
#include <amdgpu.h>
#include <amdgpu_drm.h>

#include "ariel/cmdbuf.h"
#include "ariel/device.h"
#include "ariel/heap.h"
#include "ariel/pm4.h"
#include "agc_private.h"
#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
static volatile uint32_t *g_s, *g_g, *g_c, *g_e;
static volatile uint64_t *g_uc_slots;   /* the `uc` targets (UC) */
static volatile uint64_t *g_nc_slots;   /* the other cases' targets (title memory, NC) */

/* the gate, opened by every path (lock-free: signal handlers and the watchdog call it) */
static void open_gate(void)
{
	if (g_g) {
		__atomic_store_n(g_g, 1u, __ATOMIC_SEQ_CST);
		__sync_synchronize();
	}
}

void ariel_stop(const char *why)
{
	open_gate();
	printf("[stop] %s", why);
	fflush(stdout);
	_exit(7);
}

static void on_signal(int sig)
{
	open_gate();
	static const char msg[] = "[probe] a signal: the gate opened, exit\n";
	ssize_t w = write(1, msg, sizeof msg - 1);
	(void)w;
	_exit(128 + sig);
}

static void on_exit_open(void) { open_gate(); }

/* the system's other libraries, as the submission calls them: no display, no interrupts here (as
 * vm_unmap_probe.c) */
int ariel_videoout_is_open(int handle) { return 0; }
bool ariel_agc_workload_stream_registered(uint32_t id) { return false; }
int sceVideoOutSubmitFlip(int handle, int index, int mode, int64_t arg) { return -1; }
int ariel_videoout_submit_flip_gpu(int handle, int index, int mode, int64_t arg, uint32_t gpu_ns, uint32_t extra_ns,
				   uint32_t gpu_flags) { return -1; }
void ariel_videoout_gpu_source(int (*take)(uint32_t *gpu_ns, uint32_t *extra_ns)) { }
int ariel_videoout_slot_at(uint64_t va, int *handle, uint64_t *meta) { return -1; }
int ariel_videoout_buffer_busy(int handle, int index) { return 0; }
void ariel_agc_eop_interrupt(uint32_t queue, uint32_t context) { }
void ariel_agc_eos_event(uint32_t queue) { }
void ariel_agc_tf_ring(uint64_t *base, uint32_t *size) { *base = 0, *size = 0; }
void ariel_agc_hs_offchip(uint32_t out[2]) { out[0] = 0, out[1] = 0; }
int ariel_agc_init_version(void) { return -1; }

int ariel_memory_init(struct ariel_device *d);
int sceKernelAllocateMainDirectMemory(size_t len, size_t alignment, int memory_type, int64_t *out);
int sceKernelMapDirectMemory(void **addr, size_t len, int prot, int flags, int64_t start, size_t alignment);
int ariel_direct_bo_at(uint64_t va, uint64_t len, amdgpu_bo_handle *bo, uint64_t *offset);

struct cb {
	uint32_t *bottom, *top, *cursor_up, *cursor_down;
	bool (*callback)(struct cb *cb, uint32_t dwords, void *user_data);
	void *user_data;
	uint32_t reserved_dw;
};
uint32_t *sceAgcCbSetShRegisterRangeDirect(struct cb *buf, uint32_t offset, const uint32_t *values, uint32_t count);
uint32_t *sceAgcDcbWriteData(struct cb *buf, uint8_t dst, uint8_t cachePolicy, uint64_t address, const void *data,
			     uint32_t numDwords, uint8_t increment, uint8_t writeConfirm);
uint32_t *sceAgcDcbWaitRegMem(struct cb *buf, uint8_t size, uint8_t compareFunction, uint8_t operation,
			      uint8_t cachePolicy, const volatile void *address, uint64_t reference, uint64_t mask,
			      uint32_t pollCycles);
uint32_t *sceAgcAcbWriteData(struct cb *buf, uint8_t dst, uint8_t cachePolicy, uint64_t address, const void *data,
			     uint32_t numDwords, uint8_t increment, uint8_t writeConfirm);
uint32_t *sceAgcAcbAcquireMem(struct cb *buf, uint32_t gcr, const volatile void *base, uint64_t size,
			      uint32_t poll_cycles);
struct agc_submit_packet { uint32_t *addr; uint32_t dw_num; uint8_t flags; uint8_t reserved[3]; };
int sceAgcDriverSubmitDcb(const struct agc_submit_packet *packet);
int sceAgcDriverSubmitAcb(uint32_t queue, const struct agc_submit_packet *packet);
void ariel_agc_submit_drain(void);

#define QUEUE    0x20u                  /* the title's first compute queue (AGC_CQ_FIRST), title F's 0x20 */
#define CMD_DW   4096u
/* sceAgcDcbWriteData's dst: bit 0 engine_sel, bits 1-4 dst_sel (agc_cb.c:704-716) */
#define DCB_DST_TC_L2  0x4u             /* the title's: ME, dst_sel 2 (nvd.h:140) */
#define DCB_DST_MEM    0xau             /* ME, dst_sel 5 (nvd.h:142) */
#define ACB_DST_MEM    5u               /* sceAgcAcbWriteData: dst_sel itself (agc_cb.c:1204-1210) */
#define POLICY_LRU     0u               /* nvd.h:156 */
#define POLICY_BYPASS  3u               /* nvd.h:159 */
#define WAIT_GE        5u               /* mesa sid.h:93 WAIT_REG_MEM_GREATER_OR_EQUAL */
#define WAIT_POLL      400u             /* title D's poll interval, as vm_unmap_probe.c */
#define SH_USER_DATA_0 ((R_COMPUTE_USER_DATA_0 - 0xB000u) / 4u)   /* 0x240, as vm_unmap_probe.c */
/* GCR_CNTL for RADV_CMD_FLAG_WB_L2 on GFX10 (radv_cs.c:72-85; amdgfxregs.h S_587_GL2_WB bit 15,
 * S_587_GLM_WB bit 4, S_587_GLM_INV bit 5) */
#define GCR_WB_L2      ((1u << 15) | (1u << 4) | (1u << 5))
/* ac_emit_cp_acquire_mem's whole range on GFX10, non-GFX IP: COHER_SIZE 0xffffffff, COHER_SIZE_HI
 * 0xff in 256-byte units, base 0; sceAgcAcbAcquireMem takes bytes and rounds to those units */
#define WB_SIZE_BYTES  (0xffffffffffull << 8)
#define WB_POLL_CYCLES 400u             /* / 40 = 0xA, ac_emit_cp_acquire_mem's POLL_INTERVAL */

#define FENCE_LOOK_NS  1ull             /* a fence looked at, not waited for (agc_submit_gpu.c wb_done) */
#define FENCE_END_NS   1000000000ull    /* after the open: each job the probe handed over itself */

#define LABEL_VALUE    0x63ull          /* title F's value */
#define SLOT_STRIDE    256u             /* one label per iteration, its own GL2 line */
#define MAX_ITER       64u

/* direct memory: one 1 MiB title block (NC) and the 64 KiB labels block (made UC) */
#define LABEL_LEN   0x10000u
#define UC_SLOTS    0x1000u             /* offset of the `uc` targets in the labels block */
#define OFF_GCMD    0x10000u
#define OFF_CCMD    0x20000u
#define OFF_NC      0x30000u
#define OFF_XIB     0x40000u            /* l2vmblk: the graphics IB behind the gate (X = 1) */
#define OFF_BIB     0x41000u            /* l2vmblk: the blocked compute IB (B = 1) */
#define DIRECT_LEN  0x100000u

#define S_POLL_NS      500000000ull
#define LABEL_POLL_NS  200000000ull
#define HANDOVER_NS    20000000ull      /* l2wb / l2job: the compute hand-over 20 ms into the poll */
#define E_POLL_NS      500000000ull
#define STEP_NS        50000ull         /* agc_submit.c POLL_NS, hold_poll's step */
#define WATCHDOG_NS    1500000000ull

enum vcase { C_L2, C_L2WB, C_L2JOB, C_UC, C_MEM, C_BYPASS, C_END, C_L2VM, C_L2VMBLK, NCASES };
static const char *const k_case[NCASES] = { "l2", "l2wb", "l2job", "uc", "mem", "bypass", "end", "l2vm", "l2vmblk" };

static bool case_gate(int c) { return c != C_END; }
static bool case_compute(int c) { return c == C_L2WB || c == C_L2JOB; }
static bool case_vm(int c) { return c == C_L2VM || c == C_L2VMBLK; }
static bool case_control(int c) { return c == C_UC || c == C_END; }

/* what one iteration saw (times in ns from S seen; 0 = not seen) */
struct obs {
	bool s_seen;            /* S == 1 within 500 ms of the hand-over */
	bool e_before;          /* E == 1 before the gate opened (gate cases: the gate did not hold) */
	bool c_ok;              /* compute cases: the hand-over answered 0 and C was seen before the open */
	bool e_after;           /* E == 1 after the open and the drain */
	bool after_ok;          /* the label holds 0x63 after the drain */
	uint64_t t_vis;         /* the label seen holding 0x63 within the poll window (from S) */
	uint64_t t_handover;    /* compute cases: the hand-over (from S) */
	uint64_t t_c;           /* compute cases: C seen; vm cases: the second VM's fence seen (from S) */
	bool vm_ok;             /* vm cases: the second VM's hand-over answered 0 and its fence signaled by
				 * the end of the iteration */
	bool blk_ok;            /* l2vmblk: both blocked-pair hand-overs answered 0, B read 0 at the open,
				 * 1 after it, and both fences signaled by the end of the iteration */
};

enum outcome { OUT_VISIBLE, OUT_HIDDEN, OUT_INVALID };
static const char *const k_out[3] = { "VISIBLE", "HIDDEN", "INVALID" };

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

/* ---- the judge (pure; --selftest runs it with its controls) ---- */

static enum outcome classify(int c, const struct obs *o, const char **why)
{
	*why = "";
	if (!o->s_seen)
		return *why = "the CP did not pass the write (S not seen in 500 ms)", OUT_INVALID;
	if (case_gate(c) && o->e_before)
		return *why = "the gate did not hold (E written before the open)", OUT_INVALID;
	if (case_compute(c) && !o->c_ok)
		return *why = "compute did not run while graphics waited (hand-over refused or C not seen)", OUT_INVALID;
	if (case_vm(c) && !o->vm_ok)
		return *why = "the second VM's write-back was refused or never finished", OUT_INVALID;
	if (c == C_L2VMBLK && !o->blk_ok)
		return *why = "the title VM's extra job did not stay blocked until the open, or did not run after it",
		       OUT_INVALID;
	if (!o->e_after)
		return *why = "graphics never wrote E", OUT_INVALID;
	if (!o->after_ok)
		return *why = "the label does not hold 0x63 after the job ended (the write lost)", OUT_INVALID;
	if (c == C_END)
		return OUT_VISIBLE;     /* visible once the job ended: after_ok */
	return o->t_vis ? OUT_VISIBLE : OUT_HIDDEN;
}

/* a run passes when every iteration judged and, for a control, every one is VISIBLE */
static bool run_ok(int c, const enum outcome *got, unsigned n)
{
	for (unsigned i = 0; i < n; i++) {
		if (got[i] == OUT_INVALID)
			return false;
		if (case_control(c) && got[i] != OUT_VISIBLE)
			return false;
	}
	return n > 0;
}

/* ---- the buffers ---- */

static uint8_t *g_base;

static void cb_at(struct cb *c, uint32_t *at)
{
	memset(c, 0, sizeof *c);
	c->bottom = c->cursor_up = at;
	c->top = c->cursor_down = at + CMD_DW;
}

static uint32_t cb_dw(const struct cb *c) { return (uint32_t)(c->cursor_up - c->bottom); }

/* the case's write of 0x63 (2 dwords, as the title's) */
static void case_write(struct cb *g, int c, uint64_t target)
{
	static const uint32_t v[2] = { (uint32_t)LABEL_VALUE, 0 };
	uint8_t dst = DCB_DST_TC_L2, pol = POLICY_LRU;
	if (c == C_MEM)
		dst = DCB_DST_MEM;
	if (c == C_BYPASS)
		dst = DCB_DST_MEM, pol = POLICY_BYPASS;
	sceAgcDcbWriteData(g, dst, pol, target, v, 2, 0, 1);
}

/* the graphics buffer: SET_SH_REG (ends the opening); the case's write; S = 1; (gate) G >= 1; E = 1 */
static void build_gfx(struct cb *g, int c, bool state, uint64_t target, volatile uint32_t *s,
		      volatile uint32_t *gate, volatile uint32_t *e)
{
	static const uint32_t one = 1, zero[2] = { 0, 0 };
	if (state)
		sceAgcCbSetShRegisterRangeDirect(g, SH_USER_DATA_0, zero, 2);
	if (c >= 0)
		case_write(g, c, target);
	sceAgcDcbWriteData(g, DCB_DST_MEM, POLICY_LRU, (uint64_t)(uintptr_t)s, &one, 1, 0, 1);
	if (gate)
		sceAgcDcbWaitRegMem(g, 0, WAIT_GE, 0, POLICY_LRU, gate, 1, 0xffffffffu, WAIT_POLL);
	sceAgcDcbWriteData(g, DCB_DST_MEM, POLICY_LRU, (uint64_t)(uintptr_t)e, &one, 1, 0, 1);
}

/* the compute buffer: (wb) ACQUIRE_MEM GL2_WB over all memory; C = 1 */
static void build_compute(struct cb *k, bool wb, volatile uint32_t *dst)
{
	static const uint32_t one = 1;
	if (wb)
		sceAgcAcbAcquireMem(k, GCR_WB_L2, NULL, WB_SIZE_BYTES, WB_POLL_CYCLES);
	sceAgcAcbWriteData(k, ACB_DST_MEM, POLICY_LRU, (uint64_t)(uintptr_t)dst, &one, 1, 0, 1);
}

/* amendment 3's write-back IB into `a`, padded to pad_dw: the system's own builder
 * (agc_submit_gpu.c ariel_agc_wb_build, GCR_CNTL GL2_WB | GLM_WB | GLM_INV, 0x8030), not a copy;
 * --selftest checks its words against amendment 3's */
static int wb_ib(const struct ariel_alloc *a, unsigned pad_dw, unsigned *dw)
{
	return ariel_agc_wb_build(a, pad_dw, dw) ? -1 : 0;
}

/* one WRITE_DATA of 1 to `label` (dst_sel 5 memory, WR_CONFIRM, ME: cmdbuf.h WRITE_DATA_DST_SEL_MEM,
 * WRITE_DATA_WR_CONFIRM; Mesa sid.h:84-85), padded to pad_dw: l2vmblk's X and B */
static int write1_ib(const struct ariel_alloc *a, uint64_t label, unsigned pad_dw, unsigned *dw)
{
	struct ariel_cmdbuf cb;
	ariel_cmd_begin(&cb, a);
	uint32_t *p = ariel_cmd_reserve(&cb, 5);
	if (!p)
		return -1;
	p[0] = PM4_PKT3(PM4_OP_WRITE_DATA, 3);
	p[1] = WRITE_DATA_DST_SEL_MEM | WRITE_DATA_WR_CONFIRM;
	p[2] = (uint32_t)label;
	p[3] = (uint32_t)(label >> 32);
	p[4] = 1;
	int n = ariel_cmd_end(&cb, pad_dw);
	if (n < 0)
		return -1;
	*dw = (unsigned)n;
	return 0;
}

/* PM4 walk: the first packet with opcode op, or NULL (mesa sid.h: SET_SH_REG 0x76, WAIT_REG_MEM 0x3C,
 * WRITE_DATA 0x37, ACQUIRE_MEM 0x58) */
static const uint32_t *find_op(const uint32_t *p, uint32_t dw, uint32_t op)
{
	for (uint32_t i = 0; i < dw;) {
		if (((p[i] >> 8) & 0xffu) == op)
			return p + i;
		i += ((p[i] >> 16) & 0x3fffu) + 2u;
	}
	return NULL;
}

static bool state_before_wait(const uint32_t *p, uint32_t dw)
{
	const uint32_t *s = find_op(p, dw, 0x76u), *w = find_op(p, dw, 0x3cu);
	return s && w && s < w;
}

static int selftest(void)
{
	static uint32_t buf[CMD_DW], lab[64];
	static uint64_t slot;
	struct cb g;
	/* the title's write: dword 1 0x00100200 (dst_sel 2 TC_L2, WR_CONFIRM, LRU, ME, increment) */
	cb_at(&g, buf);
	case_write(&g, C_L2, (uint64_t)(uintptr_t)&slot);
	check(cb_dw(&g) == 6 && buf[0] >> 8 == 0xc00437u && buf[1] == 0x00100200u && buf[4] == 0x63u && buf[5] == 0,
	      "the title's WRITE_DATA: header %#x, dword 1 %#x (0x00100200), data %#x %#x", buf[0], buf[1], buf[4], buf[5]);
	cb_at(&g, buf);
	case_write(&g, C_BYPASS, (uint64_t)(uintptr_t)&slot);
	check(buf[1] == 0x06100500u, "bypass: dword 1 %#x (dst_sel 5, WR_CONFIRM, policy 3: 0x06100500)", buf[1]);
	cb_at(&g, buf);
	case_write(&g, C_MEM, (uint64_t)(uintptr_t)&slot);
	check(buf[1] == 0x00100500u, "mem: dword 1 %#x (dst_sel 5, WR_CONFIRM, LRU: 0x00100500)", buf[1]);
	/* the write-back: Mesa's GFX10 compute ACQUIRE_MEM words with RADV's WB_L2 GCR */
	struct cb k;
	cb_at(&k, buf);
	build_compute(&k, true, &lab[32]);
	const uint32_t want[8] = { 0xc0065800u, 0, 0xffffffffu, 0xffu, 0, 0, 0xau, 0x8030u };
	check(cb_dw(&k) >= 8 && !memcmp(buf, want, sizeof want), "ACQUIRE_MEM words: %#x %#x %#x %#x %#x %#x %#x %#x",
	      buf[0], buf[1], buf[2], buf[3], buf[4], buf[5], buf[6], buf[7]);
	cb_at(&k, buf);
	build_compute(&k, false, &lab[32]);
	check(!find_op(buf, cb_dw(&k), 0x58u), "control: l2job's compute buffer has no ACQUIRE_MEM");
	/* the graphics shape: state before the gate; control: without it, no */
	cb_at(&g, buf);
	build_gfx(&g, C_L2, true, (uint64_t)(uintptr_t)&slot, &lab[0], &lab[16], &lab[48]);
	check(state_before_wait(buf, cb_dw(&g)), "the graphics buffer: a SET_SH_REG before its WAIT_REG_MEM");
	const uint32_t *w = find_op(buf, cb_dw(&g), 0x3cu);
	check(w && (w[1] & 7u) == WAIT_GE && w[2] == (uint32_t)(uintptr_t)&lab[16] && w[4] == 1u,
	      "the gate: function 5, on G, reference 1");
	cb_at(&g, buf);
	build_gfx(&g, C_L2, false, (uint64_t)(uintptr_t)&slot, &lab[0], &lab[16], &lab[48]);
	check(!state_before_wait(buf, cb_dw(&g)), "control: without the SET_SH_REG no state comes before the wait");
	cb_at(&g, buf);
	build_gfx(&g, C_END, true, (uint64_t)(uintptr_t)&slot, &lab[0], NULL, &lab[48]);
	check(!find_op(buf, cb_dw(&g), 0x3cu), "end: no WAIT_REG_MEM");
	/* l2vm's write-back IB: amendment 3's words (COHER_SIZE_HI 0x00ffffff, the kernel's, as
	 * ariel_cmd_acquire_mem_all), padded; control: l2wb's title-side packet is not it (0xff there) */
	memset(buf, 0xee, sizeof buf);
	struct ariel_alloc al = { (uint64_t)(uintptr_t)buf, buf, 0, sizeof buf };
	unsigned dw = 0;
	const uint32_t am3[8] = { 0xc0065800u, 0, 0xffffffffu, 0x00ffffffu, 0, 0, 0xau, 0x8030u };
	check(!wb_ib(&al, 8, &dw) && dw == 8 && !memcmp(buf, am3, sizeof am3),
	      "l2vm: amendment 3's write-back IB, %u dwords: %#x %#x %#x %#x %#x %#x %#x %#x", dw, buf[0], buf[1], buf[2],
	      buf[3], buf[4], buf[5], buf[6], buf[7]);
	check(!wb_ib(&al, 64, &dw) && dw == 64 && buf[8] >> 30 == 3u && ((buf[8] >> 8) & 0xffu) == 0x10u,
	      "l2vm: padded to the ring's alignment with a NOP (%u dwords, dword 8 %#x)", dw, buf[8]);
	static uint32_t buf2[CMD_DW];
	cb_at(&k, buf2);
	build_compute(&k, true, &lab[32]);
	check(memcmp(buf2, am3, sizeof am3) != 0, "control: l2wb's ACQUIRE_MEM differs from amendment 3's (COHER_SIZE_HI)");
	check(!write1_ib(&al, 0x123456789aull, 8, &dw) && dw == 8 && buf[0] == 0xc0033700u && buf[1] == 0x00100500u &&
	      buf[2] == 0x3456789au && buf[3] == 0x12u && buf[4] == 1u,
	      "l2vmblk: WRITE_DATA 1 to memory: %#x %#x %#x %#x %#x", buf[0], buf[1], buf[2], buf[3], buf[4]);
	check(case_vm(C_L2VM) && case_vm(C_L2VMBLK) && case_gate(C_L2VM) && case_gate(C_L2VMBLK) && !case_compute(C_L2VM) &&
	      !case_vm(C_L2WB) && !case_control(C_L2VM), "l2vm, l2vmblk: gate cases with the second VM, not controls");

	/* the judge */
	const struct obs vis = { true, false, true, true, true, 1000, 0, 0, false, false };
	struct obs hid = vis;
	hid.t_vis = 0;
	const char *why;
	check(classify(C_L2, &vis, &why) == OUT_VISIBLE && classify(C_L2, &hid, &why) == OUT_HIDDEN,
	      "l2: seen is VISIBLE, not seen is HIDDEN");
	struct obs bad[5];
	for (int i = 0; i < 5; i++)
		bad[i] = vis;
	bad[0].s_seen = false;
	bad[1].e_before = true;
	bad[2].c_ok = false;
	bad[3].e_after = false;
	bad[4].after_ok = false;
	for (int i = 0; i < 5; i++)
		check(classify(C_L2WB, &bad[i], &why) == OUT_INVALID, "control: l2wb, invalid iteration %d", i);
	check(classify(C_L2, &bad[2], &why) == OUT_VISIBLE, "c_ok matters only to the compute cases");
	check(classify(C_END, &bad[1], &why) == OUT_VISIBLE, "e_before does not matter to `end` (no gate)");
	check(classify(C_END, &hid, &why) == OUT_VISIBLE, "end: VISIBLE once the job ended");
	/* the vm cases: VISIBLE or HIDDEN as l2 once the second VM's job finished (and, l2vmblk, the
	 * blocked pair held); controls: a refused or unfinished write-back, a blocked job that ran
	 * before the open or never */
	struct obs vm = vis, vmh;
	vm.c_ok = false;
	vm.vm_ok = vm.blk_ok = true;
	vmh = vm;
	vmh.t_vis = 0;
	check(classify(C_L2VM, &vm, &why) == OUT_VISIBLE && classify(C_L2VM, &vmh, &why) == OUT_HIDDEN &&
	      classify(C_L2VMBLK, &vm, &why) == OUT_VISIBLE && classify(C_L2VMBLK, &vmh, &why) == OUT_HIDDEN,
	      "l2vm, l2vmblk: seen is VISIBLE, not seen is HIDDEN (c_ok not needed)");
	struct obs vbad = vm;
	vbad.vm_ok = false;
	check(classify(C_L2VM, &vbad, &why) == OUT_INVALID && classify(C_L2VMBLK, &vbad, &why) == OUT_INVALID,
	      "control: the second VM's write-back refused or unfinished is INVALID");
	vbad = vm;
	vbad.blk_ok = false;
	check(classify(C_L2VMBLK, &vbad, &why) == OUT_INVALID && classify(C_L2VM, &vbad, &why) == OUT_VISIBLE,
	      "control: l2vmblk with its blocked job not held is INVALID (blk_ok matters only to l2vmblk)");
	check(classify(C_L2, &vbad, &why) == OUT_VISIBLE, "vm_ok and blk_ok do not matter to l2");
	enum outcome r[3] = { OUT_VISIBLE, OUT_VISIBLE, OUT_VISIBLE };
	check(run_ok(C_UC, r, 3), "uc: all VISIBLE passes");
	r[1] = OUT_HIDDEN;
	check(!run_ok(C_UC, r, 3), "control: uc with one HIDDEN fails");
	check(run_ok(C_L2, r, 3), "l2: HIDDEN and VISIBLE both measured");
	r[2] = OUT_INVALID;
	check(!run_ok(C_L2, r, 3), "control: an INVALID iteration fails");
	check(!run_ok(C_L2, r, 0), "control: no iteration fails");
	enum outcome rv[2] = { OUT_HIDDEN, OUT_VISIBLE };
	check(run_ok(C_L2VM, rv, 2) && run_ok(C_L2VMBLK, rv, 2), "l2vm, l2vmblk: HIDDEN and VISIBLE both measured");
	printf("[selftest] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 3 : 0;
}

/* ---- the probe on the GPU ---- */

static uint64_t now_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

static void step(void)
{
	struct timespec ts = { 0, (long)STEP_NS };
	nanosleep(&ts, NULL);
}

static uint64_t poll_one(volatile uint32_t *p, uint64_t deadline)
{
	for (;;) {
		uint64_t t = now_ns();
		if (__atomic_load_n(p, __ATOMIC_ACQUIRE) == 1u)
			return t;
		if (t >= deadline)
			return 0;
		step();
	}
}

/* the watchdog: the gate closed for more than 1.5 s is opened */
static uint64_t g_closed_since;         /* 0: open */
static uint32_t g_watchdog_fired, g_done;

static void gate_close(void)
{
	__atomic_store_n(&g_closed_since, now_ns(), __ATOMIC_SEQ_CST);
	__atomic_store_n(g_g, 0u, __ATOMIC_SEQ_CST);
}

static void gate_open(void)
{
	open_gate();
	__atomic_store_n(&g_closed_since, 0, __ATOMIC_SEQ_CST);
}

static void *watchdog(void *arg)
{
	while (!__atomic_load_n(&g_done, __ATOMIC_ACQUIRE)) {
		uint64_t since = __atomic_load_n(&g_closed_since, __ATOMIC_ACQUIRE);
		if (since && now_ns() - since > WATCHDOG_NS) {
			open_gate();
			__atomic_store_n(&g_closed_since, 0, __ATOMIC_SEQ_CST);
			__atomic_store_n(&g_watchdog_fired, 1u, __ATOMIC_SEQ_CST);
			printf("[watchdog] the gate was closed for 1.5 s: opened\n");
		}
		struct timespec ts = { 0, 5000000 };
		nanosleep(&ts, NULL);
	}
	return NULL;
}

static void submit(struct cb *b, bool compute, int *ret)
{
	struct agc_submit_packet pk = { b->bottom, cb_dw(b), 0, { 0 } };
	*ret = compute ? sceAgcDriverSubmitAcb(QUEUE, &pk) : sceAgcDriverSubmitDcb(&pk);
}

static volatile uint32_t *g_x, *g_b;    /* l2vmblk: X (the graphics IB behind the gate), B (the blocked job) */

static void zero_progress(void)
{
	*g_s = 0, *g_c = 0, *g_e = 0;
	if (g_x)
		*g_x = 0, *g_b = 0;
	__sync_synchronize();
}

/* the second VM (l2vm, l2vmblk): its DRM file, device handle, context and write-back IB */
static int g_fd2 = -1;
static amdgpu_device_handle g_dev2;
static amdgpu_context_handle g_ctx2;
static struct ariel_heap g_heap2;
static struct ariel_alloc g_wb2;
static unsigned g_wb2_dw;
/* l2vmblk: the title VM's own context for the blocked compute job, and the pair's IBs */
static amdgpu_context_handle g_ctxb;
static struct ariel_alloc g_xib, g_bib;
static unsigned g_xib_dw, g_bib_dw;

/* COMPUTE ring 0's IB padding on `dev`: the graphics padding or the compute IP's ib_size_alignment,
 * the larger (agc_submit_gpu.c cq_up); 0 when the kernel offers no compute ring */
static unsigned compute_pad(amdgpu_device_handle dev, unsigned gfx_pad)
{
	struct drm_amdgpu_info_hw_ip ip;
	memset(&ip, 0, sizeof ip);
	if (amdgpu_query_hw_ip_info(dev, AMDGPU_HW_IP_COMPUTE, 0, &ip) || !ip.available_rings)
		return 0;
	return ip.ib_size_alignment / 4 > gfx_pad ? ip.ib_size_alignment / 4 : gfx_pad;
}

static int vm2_up(const struct ariel_device *d)
{
	uint32_t maj = 0, min = 0;
	if (strncmp(d->node, "/dev/dri/", 9)) {
		printf("[fail] the second VM: the first device is not a node path (%s)\n", d->node);
		return 1;
	}
	g_fd2 = open(d->node, O_RDWR | O_CLOEXEC);
	int r = g_fd2 < 0 ? -errno : amdgpu_device_initialize2(g_fd2, false, &maj, &min, &g_dev2);
	if (r || g_dev2 == d->dev) {
		printf("[fail] the second VM: %s opened again: fd %d, amdgpu_device_initialize2 %d, %s handle\n", d->node,
		       g_fd2, r, g_dev2 == d->dev ? "the SAME" : "its own");
		return 1;
	}
	unsigned pad = compute_pad(g_dev2, d->ib_pad_dw);
	struct ariel_device d2;
	memset(&d2, 0, sizeof d2);
	d2.fd = g_fd2;
	d2.dev = g_dev2;
	if (!pad || (r = amdgpu_cs_ctx_create(g_dev2, &g_ctx2)) ||
	    (r = ariel_heap_create(&d2, &g_heap2, "second VM", ARIEL_HEAP_GTT_UPLOAD, 4096, true)) ||
	    !ariel_heap_alloc(&g_heap2, 256, 256, &g_wb2) || wb_ib(&g_wb2, pad, &g_wb2_dw)) {
		printf("[fail] the second VM: compute padding %u, context or heap %d, or the IB\n", pad, r);
		return 1;
	}
	printf("[probe] a second VM: %s opened again (fd %d, its own amdgpu_device_handle and DRM file), its own "
	       "context, its own GTT heap (VA %#" PRIx64 "); amendment 3's write-back IB there, %u dwords, for "
	       "COMPUTE ring 0\n", d->node, g_fd2, g_heap2.va, g_wb2_dw);
	return 0;
}

static int vm2_wb(uint64_t *seq)
{
	struct amdgpu_cs_ib_info ib = { .ib_mc_address = g_wb2.va, .size = g_wb2_dw };
	struct amdgpu_cs_request req = { .ip_type = AMDGPU_HW_IP_COMPUTE, .ring = 0, .number_of_ibs = 1, .ibs = &ib };
	int r = amdgpu_cs_submit(g_ctx2, 0, &req, 1);
	*seq = r ? 0 : req.seq_no;
	return r;
}

/* a fence: 0 signaled, 1 not within timeout_ns, < 0 an error (agc_submit_gpu.c cq_wait) */
static int fence_at(amdgpu_context_handle ctx, uint32_t ip, uint64_t seq, uint64_t timeout_ns)
{
	struct amdgpu_cs_fence f = { .context = ctx, .ip_type = ip, .ip_instance = 0, .ring = 0, .fence = seq };
	uint32_t expired = 0;
	int r = amdgpu_cs_query_fence_status(&f, timeout_ns, 0, &expired);
	return r ? r : expired ? 0 : 1;
}

/* l2vmblk: the title VM's context for the blocked job and the pair's IBs in title memory */
static int blk_up(const struct ariel_device *d)
{
	unsigned pad = compute_pad(d->dev, d->ib_pad_dw);
	g_xib = (struct ariel_alloc){ (uint64_t)(uintptr_t)(g_base + OFF_XIB), g_base + OFF_XIB, 0, 4096 };
	g_bib = (struct ariel_alloc){ (uint64_t)(uintptr_t)(g_base + OFF_BIB), g_base + OFF_BIB, 0, 4096 };
	int r = pad ? amdgpu_cs_ctx_create(d->dev, &g_ctxb) : -1;
	if (r || write1_ib(&g_xib, (uint64_t)(uintptr_t)g_x, d->ib_pad_dw, &g_xib_dw) ||
	    write1_ib(&g_bib, (uint64_t)(uintptr_t)g_b, pad, &g_bib_dw)) {
		printf("[fail] l2vmblk: the title VM's second context (%d) or the IBs\n", r);
		return 1;
	}
	printf("[probe] l2vmblk: the title VM's own second context; X's graphics IB %u dwords, B's compute IB %u "
	       "dwords\n", g_xib_dw, g_bib_dw);
	return 0;
}

/* l2vmblk: X's IB through Ariel's graphics context (behind the waiting job), then B's compute job on
 * the title VM's second context, depending on X's fence */
static void blk_submit(int *rx, int *rb, uint64_t *xseq, uint64_t *bseq)
{
	struct agc_ib ib = { g_xib.va, g_xib_dw };
	*rb = -1;
	*xseq = *bseq = 0;
	*rx = ariel_agc_gpu()->submit(&ib, 1, xseq);
	if (*rx)
		return;
	struct amdgpu_cs_fence dep = { .context = g_ariel.dev->ctx, .ip_type = AMDGPU_HW_IP_GFX, .ip_instance = 0,
				       .ring = 0, .fence = *xseq };
	struct amdgpu_cs_ib_info info = { .ib_mc_address = g_bib.va, .size = g_bib_dw };
	struct amdgpu_cs_request req = { .ip_type = AMDGPU_HW_IP_COMPUTE, .ring = 0, .number_of_dependencies = 1,
					 .dependencies = &dep, .number_of_ibs = 1, .ibs = &info };
	*rb = amdgpu_cs_submit(g_ctxb, 0, &req, 1);
	if (!*rb)
		*bseq = req.seq_no;
}

/* the warm-up: one compute buffer, then the gate shape (no case write) opened at once */
static bool warm_up(void)
{
	struct cb g, c;
	int rg, rc;
	zero_progress();
	cb_at(&c, (uint32_t *)(void *)(g_base + OFF_CCMD));
	build_compute(&c, false, g_c);
	submit(&c, true, &rc);
	ariel_agc_submit_drain();
	check(!rc && *g_c == 1u, "warm-up: the compute buffer (SubmitAcb %d, C %u)", rc, *g_c);
	zero_progress();
	cb_at(&g, (uint32_t *)(void *)(g_base + OFF_GCMD));
	build_gfx(&g, -1, true, 0, g_s, g_g, g_e);
	gate_close();
	uint64_t t0 = now_ns();
	submit(&g, false, &rg);
	uint64_t ts = rg ? 0 : poll_one(g_s, t0 + S_POLL_NS);
	uint32_t e_before = *g_e;
	gate_open();
	uint64_t tr = now_ns();
	uint64_t te = poll_one(g_e, tr + E_POLL_NS);
	ariel_agc_submit_drain();
	printf("[probe] warm-up: graphics S seen %s%.3f ms after the hand-over, E before the open %u, E seen %.3f ms "
	       "after the CPU opened the gate\n", ts ? "" : "NOT within 500 ms; ", ts ? (ts - t0) / 1e6 : 500.0, e_before,
	       te ? (te - tr) / 1e6 : -1.0);
	check(!rg && ts, "warm-up: graphics started (SubmitDcb %d)", rg);
	check(!e_before, "warm-up: graphics held at the gate before the open");
	check(te != 0, "warm-up: the CP saw the CPU's open of the gate (E within 500 ms of it)");
	return !g_bad;
}

static void run_iter(int vc, unsigned i, struct obs *o)
{
	memset(o, 0, sizeof *o);
	volatile uint64_t *label = vc == C_UC ? (volatile uint64_t *)((volatile uint8_t *)g_uc_slots + i * SLOT_STRIDE)
					      : (volatile uint64_t *)((volatile uint8_t *)g_nc_slots + i * SLOT_STRIDE);
	zero_progress();
	struct cb g, k;
	cb_at(&g, (uint32_t *)(void *)(g_base + OFF_GCMD));
	cb_at(&k, (uint32_t *)(void *)(g_base + OFF_CCMD));
	build_gfx(&g, vc, true, (uint64_t)(uintptr_t)label, g_s, case_gate(vc) ? g_g : NULL, g_e);
	if (case_compute(vc))
		build_compute(&k, vc == C_L2WB, g_c);
	int rg = 0, rc = -1, r2 = -1, rx = -1, rb = -1;
	uint64_t seq2 = 0, xseq = 0, bseq = 0;
	uint32_t b_open = 0;
	if (case_gate(vc))
		gate_close();
	uint64_t t0 = now_ns();
	submit(&g, false, &rg);
	uint64_t ts = rg ? 0 : poll_one(g_s, t0 + S_POLL_NS);
	o->s_seen = ts != 0;
	if (ts) {
		uint64_t end = ts + LABEL_POLL_NS, handover = ts + HANDOVER_NS;
		bool handed = !case_compute(vc) && !case_vm(vc);
		if (vc == C_L2VMBLK)
			blk_submit(&rx, &rb, &xseq, &bseq);
		for (;;) {
			uint64_t t = now_ns();
			if (!handed && t >= handover) {
				o->t_handover = now_ns() - ts;
				if (case_vm(vc))
					r2 = vm2_wb(&seq2);
				else
					submit(&k, true, &rc);
				handed = true;
				t = now_ns();
			}
			if (!o->t_vis && __atomic_load_n(label, __ATOMIC_ACQUIRE) == LABEL_VALUE)
				o->t_vis = t - ts;
			if (case_compute(vc) && handed && !o->t_c && __atomic_load_n(g_c, __ATOMIC_ACQUIRE) == 1u)
				o->t_c = t - ts;
			if (case_vm(vc) && handed && !r2 && !o->t_c &&
			    fence_at(g_ctx2, AMDGPU_HW_IP_COMPUTE, seq2, FENCE_LOOK_NS) == 0)
				o->t_c = now_ns() - ts;
			bool done_vis = o->t_vis && ((!case_compute(vc) && !case_vm(vc)) || o->t_c);
			if (t >= end || (done_vis && handed))
				break;
			step();
		}
	}
	uint64_t before = *label;      /* what the CPU read last, before the open */
	o->e_before = *g_e == 1u;
	if (vc == C_L2VMBLK)
		b_open = __atomic_load_n(g_b, __ATOMIC_ACQUIRE);
	if (case_gate(vc))
		gate_open();
	uint64_t tr = now_ns();
	uint64_t te = poll_one(g_e, tr + E_POLL_NS);
	ariel_agc_submit_drain();
	/* every job the probe handed over itself, waited for: none is left on the GPU */
	int f2 = 1, fx = 1, fb = 1;
	if (case_vm(vc) && !r2)
		f2 = fence_at(g_ctx2, AMDGPU_HW_IP_COMPUTE, seq2, FENCE_END_NS);
	if (vc == C_L2VMBLK && !rx)
		fx = fence_at(g_ariel.dev->ctx, AMDGPU_HW_IP_GFX, xseq, FENCE_END_NS);
	if (vc == C_L2VMBLK && !rb)
		fb = fence_at(g_ctxb, AMDGPU_HW_IP_COMPUTE, bseq, FENCE_END_NS);
	if (case_vm(vc)) {
		o->vm_ok = !r2 && !f2;
		check(r2 || !f2, "%s %u: the second VM's write-back (fence %" PRIu64 ") not finished 1 s after the open (%d)",
		      k_case[vc], i, seq2, f2);
	}
	if (vc == C_L2VMBLK) {
		uint32_t b_after = __atomic_load_n(g_b, __ATOMIC_ACQUIRE), x_after = __atomic_load_n(g_x, __ATOMIC_ACQUIRE);
		o->blk_ok = !rx && !rb && !fx && !fb && b_open == 0u && b_after == 1u && x_after == 1u;
		check((rx || !fx) && (rb || !fb), "%s %u: the blocked pair not finished 1 s after the open (X %d, B %d)",
		      k_case[vc], i, fx, fb);
		printf("[iter] %s %2u: the title VM's blocked pair: X's graphics IB behind the gate (submit %d, fence %" PRIu64
		       "), B's compute job depending on it (submit %d, fence %" PRIu64 "); B at the open %u, after %u; X "
		       "after %u\n", k_case[vc], i, rx, xseq, rb, bseq, b_open, b_after, x_after);
	}
	o->e_after = *g_e == 1u;
	o->after_ok = *label == LABEL_VALUE;
	o->c_ok = case_compute(vc) && rc == 0 && o->t_c != 0;
	const char *why;
	enum outcome out = classify(vc, o, &why);
	printf("[iter] %s %2u: %s; S %s", k_case[vc], i, k_out[out], ts ? "" : "NOT seen");
	if (ts)
		printf("%.3f ms after the hand-over", (ts - t0) / 1e6);
	if (o->t_vis)
		printf("; label 0x63 seen %.3f ms after S", o->t_vis / 1e6);
	else if (ts && vc != C_END)
		printf("; label not seen in %.0f ms (reads %#" PRIx64 ")", LABEL_POLL_NS / 1e6, before);
	if (case_compute(vc))
		printf("; compute (%s) handed over at +%.3f ms (SubmitAcb %d), C seen %s%.3f ms after S",
		       vc == C_L2WB ? "ACQUIRE_MEM GL2_WB, C" : "C only", o->t_handover / 1e6, rc,
		       o->t_c ? "" : "NOT ", o->t_c / 1e6);
	if (case_vm(vc))
		printf("; the second VM's write-back handed over at +%.3f ms (submit %d, fence %" PRIu64 "), its fence %s%.3f "
		       "ms after S%s", o->t_handover / 1e6, r2, seq2, o->t_c ? "seen " : "NOT seen before the open, ",
		       o->t_c / 1e6, o->t_c ? " (before the open)" : "");
	if ((case_compute(vc) || case_vm(vc)) && o->t_vis && o->t_handover)
		printf("; label after the hand-over by %+.3f ms", ((double)o->t_vis - (double)o->t_handover) / 1e6);
	printf("; E before the open %u, E %s%.3f ms after the open; after the drain the label reads %#" PRIx64 "%s%s\n",
	       o->e_before, te ? "" : "NOT seen in 500 ms, ", te ? (te - tr) / 1e6 : 500.0, (uint64_t)*label,
	       *why ? ": " : "", why);
}

/* the labels' own direct block, its GPU mapping made again UC on the same BO, offset and VA
 * (vm_unmap_probe.c labels_uc; agc_submit_gpu.c:121-134 the gate BO's flags) */
static int labels_uc(struct ariel_device *d)
{
	int64_t phys = -1;
	void *m = NULL;
	amdgpu_bo_handle bo = NULL;
	uint64_t off = 0;
	if (sceKernelAllocateMainDirectMemory(LABEL_LEN, 0, 12, &phys) ||
	    sceKernelMapDirectMemory(&m, LABEL_LEN, 0x33, 0, phys, 0) ||
	    ariel_direct_bo_at((uint64_t)(uintptr_t)m, LABEL_LEN, &bo, &off)) {
		printf("[fail] the labels' direct block\n");
		return 1;
	}
	uint64_t va = (uint64_t)(uintptr_t)m;
	int ru = amdgpu_bo_va_op(bo, off, LABEL_LEN, va, 0, AMDGPU_VA_OP_UNMAP);
	int rm = ru ? 0 : amdgpu_bo_va_op_raw(d->dev, bo, off, LABEL_LEN, va,
					      AMDGPU_VM_PAGE_READABLE | AMDGPU_VM_PAGE_WRITEABLE | AMDGPU_VM_MTYPE_UC,
					      AMDGPU_VA_OP_MAP);
	if (ru || rm) {
		printf("[fail] the labels' GPU mapping made again UC at %#" PRIx64 ": unmap %d, map %d\n", va, ru, rm);
		return 1;
	}
	memset(m, 0, LABEL_LEN);
	g_s = (volatile uint32_t *)m;
	g_g = g_s + 16, g_c = g_s + 32, g_e = g_s + 48;
	g_uc_slots = (volatile uint64_t *)(void *)((uint8_t *)m + UC_SLOTS);
	/* the gate starts open: nothing waits on it until a hand-over closes it */
	open_gate();
	printf("[probe] labels S, G, C, E and the uc targets at %p (a 64 KiB direct block, its GPU mapping "
	       "AMDGPU_VM_MTYPE_UC)\n", m);
	return 0;
}

int main(int argc, char **argv)
{
	static const struct option lo[] = { { "selftest", no_argument, 0, 's' }, { 0, 0, 0, 0 } };
	int o;
	bool self = false, bad = false;
	unsigned n = 20;
	while ((o = getopt_long(argc, argv, "n:", lo, NULL)) != -1) {
		if (o == 's')
			self = true;
		else if (o == 'n') {
			char *end;
			unsigned long v = strtoul(optarg, &end, 10);
			if (*end || v == 0 || v > MAX_ITER)
				bad = true;
			n = (unsigned)v;
		} else
			bad = true;
	}
	int vc = -1;
	if (!self && optind == argc - 1)
		for (int k = 0; k < NCASES; k++)
			if (!strcmp(argv[optind], k_case[k]))
				vc = k;
	if (bad || (self ? optind != argc : vc < 0)) {
		printf("usage: %s l2|l2wb|l2job|uc|mem|bypass|end|l2vm|l2vmblk [-n 1-%u] | --selftest\n", argv[0], MAX_ITER);
		return 1;
	}
	if (self)
		return selftest();
	setvbuf(stdout, NULL, _IOLBF, 0);
	static const int sigs[] = { SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT, SIGPIPE };
	struct sigaction sa;
	memset(&sa, 0, sizeof sa);
	sa.sa_handler = on_signal;
	sigemptyset(&sa.sa_mask);
	for (unsigned k = 0; k < sizeof sigs / sizeof sigs[0]; k++)
		sigaction(sigs[k], &sa, NULL);
	atexit(on_exit_open);
	printf("[probe] case %s, %u iterations; pre-registered: %s\n", k_case[vc], n,
	       vc == C_L2 ? "HIDDEN (the write stays in the GL2 while the job waits)" :
	       vc == C_L2WB ? "VISIBLE after the compute hand-over (its GL2 write-back)" :
	       vc == C_UC ? "VISIBLE in every iteration (control)" :
	       vc == C_END ? "VISIBLE once the job ended, every iteration (control)" :
	       vc == C_L2VM ? "VISIBLE after the second VM's write-back, its fence seen before the open (inference: one "
			      "GL2 per device)" :
	       vc == C_L2VMBLK ? "as l2vm, while the title VM's extra job stays blocked behind the gate (inference)" :
	       "none (measured)");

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
	g_nc_slots = (volatile uint64_t *)(void *)(g_base + OFF_NC);
	memset((void *)(g_base + OFF_NC), 0, MAX_ITER * SLOT_STRIDE);
	__sync_synchronize();
	if (labels_uc(&dev))
		return 1;
	if (case_vm(vc) && vm2_up(&dev))
		return 1;
	if (vc == C_L2VMBLK) {
		g_x = g_s + 64, g_b = g_s + 80;         /* 256 and 320 bytes into the UC labels block */
		*g_x = 0, *g_b = 0;
		if (blk_up(&dev))
			return 1;
	}
	printf("[probe] title-memory labels (mapped as a title's, no MTYPE flag: NC) at %p, %u bytes apart\n",
	       (void *)g_nc_slots, SLOT_STRIDE);
	pthread_t wd;
	if (pthread_create(&wd, NULL, watchdog, NULL)) {
		printf("[fail] the watchdog thread\n");
		return 1;
	}
	if (!warm_up()) {
		__atomic_store_n(&g_done, 1u, __ATOMIC_RELEASE);
		pthread_join(wd, NULL);
		printf("[probe] verdict: FAIL before the case: the warm-up did not hold (above); nothing judged\n");
		return 3;
	}

	enum outcome got[MAX_ITER];
	struct obs ob[MAX_ITER];
	unsigned done = 0;
	for (unsigned i = 0; i < n; i++) {
		run_iter(vc, i, &ob[i]);
		const char *why;
		got[i] = classify(vc, &ob[i], &why);
		done++;
		if (__atomic_load_n(&g_watchdog_fired, __ATOMIC_ACQUIRE) || g_bad)
			break;
	}
	__atomic_store_n(&g_done, 1u, __ATOMIC_RELEASE);
	pthread_join(wd, NULL);
	gate_open();
	check(!g_watchdog_fired, "the watchdog did not fire");

	unsigned nv = 0, nh = 0, ni = 0, nf = 0;
	double lmin = 1e18, lmax = 0, lsum = 0, hmin = 1e18, hmax = 0, hsum = 0;
	for (unsigned i = 0; i < done; i++) {
		if (got[i] == OUT_INVALID) {
			ni++;
			continue;
		}
		nf += case_vm(vc) && ob[i].t_c;
		if (got[i] == OUT_HIDDEN) {
			nh++;
			continue;
		}
		nv++;
		if (vc == C_END)
			continue;
		double l = ob[i].t_vis / 1e6;
		lmin = l < lmin ? l : lmin, lmax = l > lmax ? l : lmax, lsum += l;
		if (case_compute(vc) || case_vm(vc)) {
			double h = ((double)ob[i].t_vis - (double)ob[i].t_handover) / 1e6;
			hmin = h < hmin ? h : hmin, hmax = h > hmax ? h : hmax, hsum += h;
		}
	}
	bool ok = run_ok(vc, got, done) && done == n;
	check(ok, "case %s: %u of %u iterations judged, %u VISIBLE, %u HIDDEN, %u INVALID%s", k_case[vc], done, n, nv, nh,
	      ni, case_control(vc) ? " (a control: every one must be VISIBLE)" : "");
	printf("[probe] case %s: %u iterations: VISIBLE %u, HIDDEN %u, INVALID %u\n", k_case[vc], done, nv, nh, ni);
	if (nv && vc != C_END)
		printf("[probe] case %s: the label seen after S: min %.3f, mean %.3f, max %.3f ms (50 us poll step)\n",
		       k_case[vc], lmin, lsum / nv, lmax);
	if (nv && (case_compute(vc) || case_vm(vc)))
		printf("[probe] case %s: the label seen after the compute hand-over: min %+.3f, mean %+.3f, max %+.3f ms\n",
		       k_case[vc], hmin, hsum / nv, hmax);
	if (case_vm(vc))
		printf("[probe] case %s: the second VM's write-back finished before the open in %u of %u judged iteration(s); "
		       "a HIDDEN one with it finished: the write-back from another VM did not show the write; without: "
		       "the job was held until the open\n", k_case[vc], nf, nv + nh);
	if (nh)
		printf("[probe] case %s: HIDDEN = not seen within %.0f ms of S while the job waited at the gate; each "
		       "then read 0x63 after the job's end\n", k_case[vc], LABEL_POLL_NS / 1e6);
	printf("[probe] verdict: %s, %d checks, %d bad. Judged: case `%s`, %u iterations, on this image. Not judged: "
	       "the other cases (each its own run; `uc` and `end` are the controls that the probe sees a visible "
	       "write), title memory in VRAM (these labels are Ariel's direct memory as allocated here), what the "
	       "console's GL2 does\n", ok && !g_bad ? "PASS" : "FAIL", g_checks, g_bad, k_case[vc], done);
	return ok && !g_bad ? 0 : 3;
}
