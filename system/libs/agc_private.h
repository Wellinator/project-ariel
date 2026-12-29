// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the private packets Ariel's libSceAgc writes into a title's command buffers and
 * its submission reads (sdk/PROPOSAL-agc-runtime.md, option 1A: type-3 NOPs with an Ariel body,
 * which the CP skips). The PS5's own encoding is not known.
 */
#ifndef ARIEL_AGC_PRIVATE_H
#define ARIEL_AGC_PRIVATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The flip (sceAgcDcbSetFlip): 7 dwords, a NOP ([K-NVD] PACKET3_NOP, count 5), then
 *   [1] AGC_FLIP_MAGIC  [2] video-out handle  [3] buffer index  [4] flip mode  [5-6] flip argument
 * The magic's first byte in memory is 0: a marker's text (sceAgcDcbPushMarker) ends at its first
 * NUL, so a marker whose first body byte is 0 is 2 dwords long, never 7.
 */
#define AGC_FLIP_DWORDS 7u
#define AGC_FLIP_MAGIC  0x50494c00u     /* bytes 00 'L' 'I' 'P' */

/*
 * The rendering wait (sceAgcDcbWaitUntilSafeForRendering): 4 dwords, a NOP (count 2), then
 *   [1] AGC_WAIT_MAGIC  [2] video-out handle  [3] display buffer index
 * The magic's first byte is 0, as the flip's: no marker is 4 dwords with it.
 */
#define AGC_WAIT_DWORDS 4u
#define AGC_WAIT_MAGIC  0x54494100u     /* bytes 00 'A' 'I' 'T' */

/* kernel_direct.c: whether [va, va + len) is GPU-visible (0 no, 1 direct memory, 2 also userptr) */
int ariel_gpu_range(uint64_t va, uint64_t len);
int ariel_gpu_image(uint64_t va, uint64_t len);   /* kernel_direct.c: a module image made GPU-visible */

/* videoout.c: whether a port is open; whether a display buffer is on the screen or in a flip not
 * yet shown (1), or neither (0) */
int ariel_videoout_is_open(int handle);
int ariel_videoout_buffer_busy(int handle, int index);
int ariel_videoout_slot_at(uint64_t va, int *handle, uint64_t *meta);

/* agc_dump.c: ARIEL_SUBMIT_DUMP, the title's submission n and the memory it points at, to files */
int ariel_agc_dump(unsigned n, const uint32_t *p, uint32_t dw);
/* the same, made ms after the start (ARIEL_SUBMIT_DUMP_SECONDS) */
int ariel_agc_dump_at(unsigned n, const uint32_t *p, uint32_t dw, uint64_t ms);

/* agc_flat_slot.c (sdk/PROPOSAL-flat-slot.md): at a draw, the pixel shader at va with `flat` =
 * the inputs whose SPI_PS_INPUT_CNTL has FLAT_SHADE; its v_interp_mov P10 / P20 reads of them are
 * rewritten to P0 the first time it is drawn. The words rewritten now (0 for a program already
 * known), or -1 with the reason in why (the caller stops). ariel_gfx10_insn_dwords: the dwords of
 * the gfx10 instruction at w (reads w[1] for a 64-bit encoding), 0 for one it does not know.
 * The draw: its SPI_PS_INPUT_CNTL_0..31 (cntl[n] counts only where `written` has bit n; the others
 * hold CLEAR_STATE's 0), and, for the 3A stop's log only, the packet that set SPI_SHADER_PGM_LO_PS
 * (lo_by "SET_SH_REG" or "LOAD_SH_REG_INDEX", NULL if unknown; lo_at its dword, lo_where the jump
 * target it lies in or 0, lo_head its header; lo_array the pair's address for LOAD_SH_REG_INDEX). */
struct agc_flat_draw {
	const uint32_t *cntl;
	uint32_t written;
	const char *lo_by;
	uint32_t lo_at, lo_head;
	uint64_t lo_where, lo_array;
};
int ariel_agc_flat_slot(uint64_t va, const struct agc_flat_draw *d, char *why, size_t n);
unsigned ariel_gfx10_insn_dwords(const uint32_t *w);

/* agc_submit.c: ARIEL_DIAG_HTILE (a diagnosis, not the console's way): none or "off"; any other
 * value stops the run. For the tests, the DB_Z_INFO values the last ariel_agc_submit_check()
 * cleared. */
enum { AGC_DIAG_HTILE_NONE, AGC_DIAG_HTILE_OFF };
int ariel_agc_diag_htile(void);
extern unsigned ariel_agc_submit_check_htile;

/* agc_submit.c: ARIEL_AGC_NOP_DRAWS="LO:HI[:MIN_DWORDS]" (a diagnosis, not the console's way; read
 * once): the draw packets of graphics buffer `nth` at dwords [LO, HI] made NOPs of the same length,
 * in the title's memory; returns how many. 0 and nothing written with the variable unset. */
unsigned ariel_agc_nop_draws(uint32_t *p, uint32_t dw, unsigned nth);

/* agc_submit.c: the registers of the internal register-default groups of `version` (the one
 * sceAgcInit recorded, -1 none; agc_defaults.h), one SET_CONTEXT_REG / SET_SH_REG /
 * SET_UCONFIG_REG each, the context bank first, then the SH bank, then the uconfig bank, each in
 * table order, recorded into cb after the system preamble (sdk/PROPOSAL-htile-surface.md 2B and
 * amendment 1). compute: only the COMPUTE_* SH registers (a compute queue's preamble). n[0..2]:
 * how many of each bank were written. Returns the total (0: no sceAgcInit or no table for that
 * version), -1 when cb is full or an offset lies outside its bank. */
struct ariel_cmdbuf;
int ariel_agc_internal_regs(struct ariel_cmdbuf *cb, int version, bool compute, unsigned n[3]);
/* agc_submit.c: the occlusion counts' set-up, PIXEL_PIPE_STAT_CONTROL, recorded into cb after the
 * registers above, graphics ring only; rb_mask: the enabled render backends. False when cb is full. */
bool ariel_agc_pixel_pipe_stat(struct ariel_cmdbuf *cb, uint32_t rb_mask);
/* agc.c: the version sceAgcInit / sceAgcInit_0090 recorded, or -1 */
int ariel_agc_init_version(void);
/* agc_submit_gpu.c: amendment 3's GL2 write-back IB (agc_gpu_ops wb below) into `a`, padded to
 * pad_dw dwords; its length in *dw. 0, or -8 when it does not fit. Shared with
 * system/label_vis_probe.c (cases l2vm, l2vmblk), so the probe measures the IB the system hands over */
struct ariel_alloc;
int ariel_agc_wb_build(const struct ariel_alloc *a, unsigned pad_dw, unsigned *dw);

/*
 * The library's own memory for sceAgcDcbContextStateOp_0100 (sdk/PROPOSAL-context-state.md, C-A;
 * research/libSceAgc-spec/context-state-op-and-board.md). The libSceAgc module of title D's
 * dump sets it up once, in the common initializer both sceAgcInit and sceAgcInit_0090 run
 * (module+0x8a20): an 8-byte label set to {0, 1} (module+0x8c2f) and a 0x2000-byte list of up to
 * 0x400 {context-register dword offset, value} pairs, sorted by offset (record bank 0,
 * module+0x8d6f..+0x90ce); only the first initialisation's list is published (module+0x8efd..
 * +0x8f7d). agc.c fills this record at the first sceAgcInit* and sets `ready` last (release);
 * agc_cb.c writes the operations from it and agc_submit.c accepts exactly these addresses. The
 * memory is the system's (agc_submit_gpu.c lib_mem), so its GPU address is not its CPU one.
 * list_va 0: no list for `version` (named by the reader: agc_cb.c ctx_list_missing).
 */
struct agc_ctx_mem {
	bool ready;                     /* the label is set up (read with __atomic_load_n, acquire) */
	uint32_t version;               /* the first sceAgcInit*'s version */
	uint64_t label_va;              /* 8 bytes, GPU-written (ATOMIC_MEM), CPU-mapped */
	volatile uint32_t *label_cpu;
	uint64_t list_va;               /* the pairs, CPU-written once, GPU-read (LOAD_CONTEXT_REG_INDEX) */
	const uint32_t *list_cpu;
	uint32_t count;                 /* populated pairs */
};
extern struct agc_ctx_mem ariel_agc_ctx;        /* defined in agc_cb.c, written by agc.c */
#define AGC_CTX_LIST_MAX 0x400u
/* agc.c: the list from a public and an internal context bank: every pair, the internal ones and
 * later ones overriding earlier ones by offset, sorted by offset, into out (2 * AGC_CTX_LIST_MAX
 * dwords); the count, or -1 for an offset at or past AGC_CTX_LIST_MAX. For the tests too. */
struct agc_reg;
int ariel_agc_ctx_list(const struct agc_reg *pub, uint32_t npub, const struct agc_reg *in, uint32_t nin,
		       uint32_t *out);
/* agc.c: the module's patch of a version 12 (or below 11) list on a trinity-mode console: the pair
 * of offset 0x212 takes 0x2400; 1 patched, 0 no such pair (the module then prints its message). For
 * the tests too. */
int ariel_agc_ctx_trinity_patch(uint32_t *list, uint32_t n);

/*
 * The GPU side of sceAgcDriverSubmitDcb (agc_submit_gpu.c on the board, a fake in the board-free
 * test). One title buffer is one amdgpu submission of several IBs, all on the GFX ring
 * (sdk/PROPOSAL-title-submit.md 2A): the system's preamble, then the title's runs where they lie,
 * each cut followed by a mark, an IB of the system's that writes a label at the end of the pipe.
 */
struct agc_ib {
	uint64_t va;
	uint32_t dw;
};
/*
 * A cut is a point of the buffer the system acts at (a flip, a rendering wait, an interrupt release);
 * each has a slot of its own (mark or gate IB, label, stamps) in its submission, numbered from 0 in
 * each one. A buffer holds as many cuts as the title writes: the slots (agc_submit_gpu.c, "The
 * slots") and the host tables grow. AGC_SMALL_CUTS: those kept without an allocation (the census on
 * the title's stack, the queued job, the first bank of slots); not a limit. AGC_MAX_SLOTS: the slots
 * of one submission the tables can number; a buffer of the packet's 0xfffff dwords cannot reach it
 * (an interrupt release is 8 dwords, 131071 of them).
 */
#define AGC_SMALL_CUTS 16
#define AGC_MAX_SLOTS  (AGC_SMALL_CUTS << 15)

/*
 * The color target a title rendered a display buffer into, as its buffer left the CB registers
 * (context dword offsets from 0x28000, mesa gfx10.json): cb[] = CB_COLORn_BASE .. CB_COLORn_DCC_BASE
 * (0x318 + 0xf n .. + 0xd: BASE, PITCH, SLICE, VIEW, INFO, ATTRIB, DCC_CONTROL, CMASK, CMASK_SLICE,
 * FMASK, FMASK_SLICE, CLEAR_WORD0, CLEAR_WORD1, DCC_BASE), then CB_COLORn_BASE_EXT (0x390 + n),
 * _CMASK_BASE_EXT (0x398 + n), _FMASK_BASE_EXT (0x3a0 + n), _DCC_BASE_EXT (0x3a8 + n), _ATTRIB2
 * (0x3b0 + n), _ATTRIB3 (0x3b8 + n). The DCC decompress before its flip programs CB0 with them
 * (sdk/PROPOSAL-agc-runtime.md, amendment 1). dcc_va / dcc_bytes: the CB's DCC keys, written as
 * uncompressed afterwards; width / height from ATTRIB2.
 */
struct agc_target {
	uint32_t cb[14];
	uint32_t base_ext, cmask_base_ext, fmask_base_ext, dcc_base_ext, attrib2, attrib3;
	uint32_t width, height;
	uint64_t dcc_va, dcc_bytes;
};
/* the kernel's limit for one GFX job (linux amdgpu_cs.c:127, amdgpu_ring.c:58 amdgpu_ring_max_ibs);
 * past it the job's IBs are called from one IB of the system's (agc_submit.c, "A job past the
 * kernel's IB limit") */
#define AGC_MAX_IBS 192
/* the kernel's limit for one compute job (linux v6.18 amdgpu_ring.c:63-64 amdgpu_ring_max_ibs); past
 * it the buffer goes on in a further job (agc_submit.c, the same comment) */
#define AGC_MAX_CQ_IBS 125
struct agc_gpu_ops {
	/* the preamble IB for the title's current tessellation rings (0, or the run stops) */
	int (*preamble)(struct agc_ib *ib);
	/* mark k: an IB that writes `value` to label k once all earlier work is done */
	int (*mark)(unsigned k, uint32_t value, struct agc_ib *ib);
	/* label k as the CPU reads it now */
	uint32_t (*label)(unsigned k);
	/* one submission of n IBs; 0 and the fence's sequence, or the kernel's error */
	int (*submit)(const struct agc_ib *ibs, unsigned n, uint64_t *seq);
	/* 0 signaled, 1 not within timeout_ns, < 0 an error */
	int (*wait)(uint64_t seq, uint64_t timeout_ns);
	/* the trace (ARIEL_SUBMIT_TRACE=1): IB i writes `value` to the trace label when the CP reaches it
	 * (WRITE_DATA, not at the end of the pipe), after a CS_PARTIAL_FLUSH when cs_flush (then it is
	 * written once every earlier dispatch has finished); the label as the CPU reads it now; its
	 * reset to 0 */
	int (*trace)(unsigned i, uint32_t value, bool cs_flush, struct agc_ib *ib);
	uint32_t (*trace_label)(void);
	void (*trace_reset)(void);
	/* gate k: an IB that holds the CP (WAIT_REG_MEM on the ME, then PFP_SYNC_ME) until gate k's
	 * label holds `value`; the CPU's write of it */
	int (*gate)(unsigned k, uint32_t value, struct agc_ib *ib);
	void (*open_gate)(unsigned k, uint32_t value);
	/* decompress k: an IB that decompresses the target's DCC in place (a full-target draw with
	 * CB_COLOR_CONTROL.MODE CB_DCC_DECOMPRESS) and writes its DCC keys as uncompressed, before the
	 * mark of a flip cut */
	int (*decompress)(unsigned k, const struct agc_target *t, struct agc_ib *ib);
	/* pass k's GPU time once its flip's mark is reached (GPU counter values in its IB): ns[0] the
	 * flush before it (with the title's work still in the pipe), ns[1] the pass itself; 0, or -1
	 * when a value is missing */
	int (*decompress_time)(unsigned k, uint64_t ns[2]);
	/*
	 * A title's compute queue (sdk/PROPOSAL-compute-queue/proposal.md 1B/1A, 2A): one ordered stream per
	 * title queue (0x20..0x58), carried out by that queue's own worker. The same shape as the
	 * graphics ops above with the queue named: the compute preamble IB
	 * (ariel_cmd_compute_system_preamble), mark k of that queue (an end-of-pipe RELEASE_MEM that
	 * writes `value` to the queue's own label k), that label as the CPU reads it, one submission of
	 * n IBs on that queue, and the wait for its fence (0 signaled, 1 not within timeout_ns, < 0 an
	 * error). On the board (agc_submit_gpu.c) an amdgpu context per title queue on compute ring 0
	 * (option 1B, taken 2026-11-12, kept 2026-11-13 by the probe of amendment 1, F2 A); NULL ops
	 * stop a compute buffer by name.
	 */
	int (*cq_preamble)(uint32_t queue, struct agc_ib *ib);
	int (*cq_mark)(uint32_t queue, unsigned k, uint32_t value, struct agc_ib *ib);
	uint32_t (*cq_label)(uint32_t queue, unsigned k);
	int (*cq_submit)(uint32_t queue, const struct agc_ib *ibs, unsigned n, uint64_t *seq);
	int (*cq_wait)(uint32_t queue, uint64_t seq, uint64_t timeout_ns);
	/*
	 * GPU time per frame (sdk/PROPOSAL-gpu-frame-time.md 1A, as amended): the stamps of the
	 * graphics submission in flight (one at a time: the worker waits for each fence). stamp_ib
	 * makes the IB of the start stamp (end false) or of the end stamp
	 * (end true), both bottom of pipe; mark k's IB stamps bottom of pipe before its signal, gate
	 * k's bottom of pipe before its wait and top of pipe after its PFP_SYNC_ME (each zeroed when its
	 * IB is made). stamp reads one
	 * (AGC_STAMP_*) in ns of the GPU counter, 0 while it is not written. NULL: no GPU time.
	 */
	int (*stamp_ib)(bool end, struct agc_ib *ib);
	uint64_t (*stamp)(unsigned slot);
	/*
	 * The library's own GPU-visible memory (struct agc_ctx_mem below): `bytes` from the system's
	 * heaps, 256-byte aligned, zeroed; gpu_writes: the labels' heap (GTT readback, what the GPU
	 * writes and the CPU reads), else the IBs' (GTT upload, what the CPU writes once and the GPU
	 * reads; the heaps tests/core/ctxstate_probe.c gave the label and the list on the board). 0,
	 * or < 0 with no device or no room. NULL: sceAgcInit* stops by name.
	 */
	int (*lib_mem)(uint32_t bytes, bool gpu_writes, uint64_t *va, void **cpu);
	/*
	 * The GL2 write-back while a wait carried on the CPU misses (sdk/PROPOSAL-compute-queue/
	 * amendment-3.md): wb hands one small job to queue `queue` (0 the graphics ring, through the
	 * graphics context; else that title queue's context on the compute ring), its one IB an
	 * ACQUIRE_MEM over all memory with GCR_CNTL GL2_WB | GLM_WB | GLM_INV, and gives its fence's
	 * sequence; 0, or the kernel's error. wb_done looks at that fence without blocking: 0 signaled,
	 * 1 not yet, < 0 an error. NULL: no write-back (the tests' fakes that do not judge it).
	 *
	 * Amendment 4 (G4-A, sdk/PROPOSAL-compute-queue/amendment-4.md): queue AGC_WB_SYSTEM_VM hands
	 * it over from the system's own VM instead (a second DRM file of the render node, its own
	 * context, on its compute ring), and wb_done(AGC_WB_SYSTEM_VM, seq) looks at that context's
	 * fence. wb_vm makes that VM at its first call and gives the same answer after: 0 made, < 0 it
	 * could not be (the backend's step that failed, never retried). agc_submit.c hands every
	 * write-back to AGC_WB_SYSTEM_VM once wb_vm answered 0, else to the held queue as amendment 3
	 * (named once). NULL wb_vm: amendment 3's path (the tests' fakes of amendment 3).
	 */
	int (*wb)(uint32_t queue, uint64_t *seq);
	int (*wb_done)(uint32_t queue, uint64_t seq);
	int (*wb_vm)(void);
	/*
	 * An IB of the system's holding these dwords, padded, on queue `queue` (0 graphics): one per
	 * queue at a time, its memory reused by the next call (the worker waits for each job's fence).
	 * agc_submit.c "A job past the kernel's IB limit" writes the words. 0, or < 0 with no memory.
	 */
	int (*cmd_ib)(uint32_t queue, const uint32_t *words, unsigned dw, struct agc_ib *ib);
	/*
	 * An IB of the system's on compute queue `queue` that copies the bytes[k] bytes at va[k] (4-byte
	 * aligned; 0 bytes: none) into the system's memory when the CP reaches it; cpu[k]: the copy, to be
	 * read once the job's fence signaled. `first`: the job's first one (the memory of the job before
	 * is used again). At most one per run of a job. 0, or < 0 with no memory.
	 */
	int (*cq_save)(uint32_t queue, bool first, const uint64_t va[2], const uint32_t bytes[2], struct agc_ib *ib,
		       uint32_t *cpu[2]);
};
/* agc_gpu_ops wb / wb_done: the system's own VM (amendment 4), not a queue of the title's (the
 * graphics queue is 0, the title's compute queues AGC_CQ_FIRST..AGC_CQ_END - 1) */
#define AGC_WB_SYSTEM_VM 0xffffffffu

#define AGC_STAMP_START            0u
#define AGC_STAMP_END              1u
#define AGC_STAMP_MARK(k)          (2u + 3u * (k))
#define AGC_STAMP_GATE_BEFORE(k)   (3u + 3u * (k))
#define AGC_STAMP_GATE_AFTER(k)    (4u + 3u * (k))

/*
 * The split of the GPU's busy time at the flips (agc_submit.c; sdk/PROPOSAL-gpu-frame-time.md 1A,
 * 2A). A cursor follows the stamps in the order the GPU wrote them; each segment from the cursor
 * to the next stamp is busy time of the open frame. A buffer's start re-anchors the cursor (the
 * gap since the previous buffer is not counted); a gate adds up to its bottom-of-pipe stamp and
 * moves the cursor to the later of that stamp and its top-of-pipe one (the wait counts only while
 * the pipe was empty); a flip's mark closes the frame: busy = the title's time + the system's
 * extra time (the DCC decompress pass, given with the flip), the title's time reported without it.
 * A stamp missing or going back makes the open frame unknown (never a guess) and leaves the cursor
 * unanchored until the next stamp; a frame that starts unanchored is unknown.
 * A buffer's end moves the open frame's time so far into `done` (its fence reached): a flip the
 * title makes from the CPU takes `done` alone (3A: ariel_agc_split_cpu_flip, the work still on the
 * GPU goes to the next frame); a flip's mark takes `done` and the open part. `on`: a buffer with
 * stamps has started (before it a CPU flip has no GPU time at all, not 0).
 * `wall` and `nofold` are the test's controls only (option 1B: a gate counts as busy time; a
 * buffer's end not moved into `done`, so a CPU flip reads nothing).
 */
struct agc_gpu_frame {
	uint64_t title_ns;              /* the title's work (its runs, the system's preamble and marks) */
	uint64_t extra_ns;              /* the system's extra pass (the DCC decompress), 0 with none */
	bool known;
};
struct agc_split {
	uint64_t cursor;                /* ns of the GPU counter; 0: unanchored */
	uint64_t busy_ns, extra_ns;     /* the open frame so far */
	bool known;
	uint64_t done_ns;               /* the buffers finished since the last flip (the part of the open frame
					 * a CPU flip can take) */
	bool done_known;
	bool on;
	bool wall, nofold;
};
void ariel_agc_split_init(struct agc_split *s);
void ariel_agc_split_start(struct agc_split *s, uint64_t start_ns);
void ariel_agc_split_gate(struct agc_split *s, uint64_t before_ns, uint64_t after_ns);
/* a mark; true when it was a flip's (the frame closed into *out). extra_known false: the pass's
 * time was not read, the frame unknown */
bool ariel_agc_split_mark(struct agc_split *s, uint64_t mark_ns, bool flip, uint64_t extra_ns, bool extra_known,
			  struct agc_gpu_frame *out);
void ariel_agc_split_end(struct agc_split *s, uint64_t end_ns);
/* agc_submit.c, the GPU time per buffer place (for the test) */
unsigned ariel_agc_submit_place(unsigned i, uint32_t *last_ns, unsigned *unknown, unsigned *frames);
/* a flip from the CPU: false with no stamps yet (`on` false), else the finished buffers' frame into *out */
bool ariel_agc_split_cpu_flip(struct agc_split *s, struct agc_gpu_frame *out);
/* the frame's values as the flip carries them (frame_ring.h: uint32 ns, saturated; ARIEL_FR_GPU) */
void ariel_agc_gpu_frame_flip(const struct agc_gpu_frame *f, uint32_t *gpu_ns, uint32_t *extra_ns, uint32_t *flags);
int ariel_videoout_submit_flip_gpu(int handle, int index, int mode, int64_t arg, uint32_t gpu_ns, uint32_t extra_ns,
				   uint32_t gpu_flags);
void ariel_videoout_gpu_source(int (*take)(uint32_t *gpu_ns, uint32_t *extra_ns));
/* the last frames the worker closed, oldest first (at most max, AGC_GPU_FRAMES kept); how many */
#define AGC_GPU_FRAMES 64u
unsigned ariel_agc_submit_gpu_frames(struct agc_gpu_frame *out, unsigned max);

/* the title's compute queues (AnyPS5 6c1efc7 SubmissionRing.hpp:12-13, Acb.cpp:13-27): SubmitAcb
 * takes [AGC_CQ_FIRST, AGC_CQ_END), SubmitMultiAcbs [AGC_CQ_FIRST, AGC_CQ_MULTI_END) */
#define AGC_CQ_FIRST     0x20u
#define AGC_CQ_END       0x59u
#define AGC_CQ_MULTI_END 0x58u

/* agc_submit.c, for the quarantine of a removed flexible mapping (kernel_direct.c;
 * sdk/PROPOSAL-vm-unmap-sync/proposal.md, "Safety"): the last buffer handed over on each title queue
 * (graphics first, then the compute queues), and whether every buffer up to a mark has finished (its
 * worker carried it out: its fence reached). ariel_agc_submit_mark answers false when none of them is
 * pending. Neither waits; each takes the queues' lock briefly. */
#define AGC_QUEUES (1u + AGC_CQ_END - AGC_CQ_FIRST)
struct agc_mark {
	uint32_t serial[AGC_QUEUES];
};
bool ariel_agc_submit_mark(struct agc_mark *m);
bool ariel_agc_submit_finished(const struct agc_mark *m);

/* a WAIT_REG_MEM on memory a buffer holds: its dword, address (as the CP reads it: bits 1-0 clear,
 * the 64-bit form's 2-0), reference and mask (the 64-bit form's whole: dwords 4-5 and 6-7), its
 * compare function (dword 1 bits 0-2) and whether it is the 64-bit form; named when the buffer does
 * not finish (3A), or carried out on the CPU (amendment 2, W-A) */
struct agc_memwait {
	uint32_t at;
	uint64_t va;
	uint64_t ref, mask;
	uint8_t func;
	bool wide;
};
#define AGC_MAX_WAITS 16     /* title C's Acb: 4 */

/* for the tests' controls only: false turns off the cut at a wait on memory in a buffer's opening
 * (sdk/PROPOSAL-compute-queue/amendment-2.md, W-A; agc_submit.c "The waits carried on the CPU"), so the
 * same buffer gives the single job it gave before W-A; true when never set */
void ariel_agc_submit_cut_waits(bool on);
/* for the tests: takes n of the tessellated-draw lists as walks in flight would (agc_submit.c); the
 * number taken */
unsigned ariel_agc_submit_tess_lists_hold(unsigned n);
/* for the tests only: when a hold's first line comes (2 s when never set) and the interval of the
 * next ones (10 s when never set) (W4-a) */
void ariel_agc_submit_hold_lines(uint64_t first_ns, uint64_t again_ns);

/* a COPY_DATA into memory a compute buffer holds: its dword, destination and size (4 or 8 bytes);
 * for the first AGC_COPIES_LOGGED buffers of each compute queue the values there are printed once
 * the buffer is done (sdk/PROPOSAL-compute-queue/proposal.md, Concretely 5: title C's timestamps) */
struct agc_copy {
	uint32_t at;
	uint64_t va;
	uint32_t bytes;
};
#define AGC_MAX_COPIES    4
#define AGC_COPIES_LOGGED 4u
/* for the tests: walk `p` as a buffer of `queue`; its COPY_DATAs into memory (up to AGC_MAX_COPIES
 * into out) and how many it holds */
unsigned ariel_agc_submit_check_copies(uint32_t queue, const uint32_t *p, uint32_t dw, struct agc_copy *out);
/* a memory location a buffer writes (the stop's report of the pending buffers, "What the pending
 * buffers would write"): its address, the packet of its last write (AGC_W_*), that write's dword,
 * the value when the packet carries it (value_known), its size, and how many writes the buffer
 * makes there; for ATOMIC_MEM `op` is the atomic operation (dword 1 [6:0]) and `value` its source.
 * Timestamps (RELEASE_MEM data selector 3, COPY_DATA from the GPU clock) are only counted. */
enum { AGC_W_WRITE_DATA, AGC_W_RELEASE_MEM, AGC_W_COPY_DATA, AGC_W_COND_WRITE, AGC_W_ATOMIC_MEM };
struct agc_write {
	uint64_t va, value;
	uint32_t at, count;
	uint8_t kind, bytes, op;
	bool value_known;
	uint32_t ctl[2];        /* WRITE_DATA: dword 1; RELEASE_MEM: dwords 1 and 2; else 0 */
};
#define AGC_MAX_WRITES 24
/* for the tests: walk `p` as a buffer of `queue`; the distinct locations it writes (up to
 * AGC_MAX_WRITES into out, the last write to each), how many there are, and its timestamps */
unsigned ariel_agc_submit_check_writes(uint32_t queue, const uint32_t *p, uint32_t dw, struct agc_write *out,
				       unsigned *timestamps);
const struct agc_gpu_ops *ariel_agc_gpu(void);
/* agc_submit.c, for the host tests only: fix B's bound (an exit waiting for the kernel to time out a
 * job still on a ring; default 12 s, the kernel's 10 s job timeout + 2 s, settle_kernel) */
void ariel_agc_submit_kernel_wait_bound(uint64_t ns);
/* the cache path of a WRITE_DATA's or RELEASE_MEM's write, decoded from its control dwords (ctl):
 * the stop's report of the pending buffers; "" for the other kinds */
void ariel_agc_write_path(const struct agc_write *w, char *buf, size_t n);

/* One pending buffer as the stop's report sees it (agc_submit.c ariel_agc_submit_pending_list, for
 * the stop dump of agc_dump.c): its queue (0 graphics), serial, address and size, its state, its
 * waits (those of its opening carried on the CPU first, `opening` set; then those left on the GPU,
 * `gpu_waits` of them in all, the first AGC_MAX_WAITS kept) and the locations it writes. */
#define AGC_PENDING_HOLDS 16    /* the waits carried on the CPU the report keeps, the first ones */
struct agc_pending_buf {
	uint32_t queue, serial, dw;
	uint64_t va;
	const char *state;
	unsigned nwaits, gpu_waits;
	struct agc_memwait wait[AGC_PENDING_HOLDS + AGC_MAX_WAITS];
	bool opening[AGC_PENDING_HOLDS + AGC_MAX_WAITS];
	unsigned writes, writes_lost;
	struct agc_write write[AGC_MAX_WRITES];
};
/* agc_submit.c: every pending buffer of every queue (the [pending] report's, in its order), at most
 * max into out; how many there are (more than max: the rest not copied). The queues' lock as the
 * report takes it (trylock for 10 ms, else read as it stands). */
unsigned ariel_agc_submit_pending_list(struct agc_pending_buf *out, unsigned max);
/* agc_dump.c, the stop dump: at a stop for a buffer that did not reach a cut or whose fence did not
 * signal in 2 s, every pending buffer, the buffers it calls and the stopped buffer's programs to a
 * persistent folder, before the teardown (always on; bounded in bytes and time). The stopped buffer:
 * its queue and serial. 0 written (perhaps in part), -1 no folder could be made. */
int ariel_agc_stop_dump(uint32_t queue, uint32_t serial, const char *why);
/* for the host tests only: the folder the stop dump makes its own folder in (NULL: the system
 * root's system_data/priv/ariel/stop-dumps) and the fallback (NULL: /tmp/ariel-stop-dumps); the
 * folder of the last dump ("" none) */
void ariel_agc_stop_dump_where(const char *base, const char *fallback);
const char *ariel_agc_stop_dump_last(void);
/* for the host tests only: the image's commit stamp stop.txt's second line reads (NULL: its own,
 * /etc/arielos-commit; build_stamp.h) */
void ariel_agc_stop_dump_stamp(const char *image);
/* for the host tests only: the stop dump's time bound (0: its own, 2.5 s) */
void ariel_agc_stop_dump_bound(uint64_t ns);
/* for the host tests only: called (NULL: never, as on the board) when a dump has begun, before its
 * folder (AGC_SD_HOOK_HOLD; the test may hold it there); after each chunk of a file is written and
 * fsynced (AGC_SD_HOOK_CHUNK, done of the file's n bytes); and at each poll of a second stop that
 * waits for the dump in progress (AGC_SD_HOOK_WAIT; done and n 0 in the other two); after a chunk's
 * fsync (AGC_SD_HOOK_SYNC, done and n 0) and after the window's one syncfs (AGC_SD_HOOK_SYNC, 1, 1) */
enum { AGC_SD_HOOK_HOLD, AGC_SD_HOOK_CHUNK, AGC_SD_HOOK_WAIT, AGC_SD_HOOK_SYNC };
void ariel_agc_stop_dump_hook(void (*fn)(int point, size_t done, size_t n));

/* agc_driver.c: the tessellation rings the title set, and the end-of-pipe interrupt's event */
void ariel_agc_tf_ring(uint64_t *base, uint32_t *size);
void ariel_agc_hs_offchip(uint32_t out[2]);
void ariel_agc_eop_interrupt(uint32_t queue, uint32_t context);
/* agc_driver.c: the end-of-submission event (context 0), not replacing the data of a pending one */
void ariel_agc_eos_event(uint32_t queue);
/* agc_driver.c: whether sceAgcDriverRegisterWorkloadStream registered `id` (and it is not
 * unregistered since) */
bool ariel_agc_workload_stream_registered(uint32_t id);
/* the console's workload table (one 64-bit mask of active workloads per stream at 8 * stream; the
 * SPRX's ATOMIC_MEMs on it, measured on a PS5, research/libSceAgc-spec/class-a.md "Class A, step 3") */
#define AGC_WORKLOAD_TABLE 0xfe003a000ull
/* videoout.c */
int sceVideoOutSubmitFlip(int handle, int index, int mode, int64_t arg);

#endif
