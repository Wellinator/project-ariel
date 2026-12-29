// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceAgcDriver: the GPU side of a title's submission (agc_submit.c;
 * sdk/PROPOSAL-title-submit.md 1A, 2A, 3A).
 *
 * The system's own GPU memory lies in the high VA range (ariel_heap_create_va32(): libdrm's
 * AMDGPU_VA_RANGE_HIGH), never where a title maps (kernel_direct.c places a title's mappings below
 * 0xFC00000000). Every BO here and every direct-memory BO is VM_ALWAYS_VALID, so a submission
 * needs no BO list (heap.h; the walk stops on the flexible userptr ranges that would).
 *
 *   preamble  ariel_cmd_gfx_system_preamble() (sdk draw.h): CONTEXT_CONTROL, CLEAR_STATE, RADV's
 *             GFX10 preamble, the title's tessellation rings when it set them, then the context,
 *             SH and uconfig registers of the internal register defaults of the title's sceAgcInit
 *             version (agc_submit.c ariel_agc_internal_regs; sdk/PROPOSAL-htile-surface.md 2B and
 *             amendment 1), then the occlusion counts' set-up (ariel_agc_pixel_pipe_stat). Made
 *             again only when the rings or the version change.
 *   mark k    ariel_cmd_signal() (cmdbuf.h): RELEASE_MEM CACHE_FLUSH_AND_INV_TS with the kernel's
 *             fence write-back (L2 and GLM), writing a 32-bit value to label k once all earlier
 *             work is done and its writes are in memory: the point a flip may be shown at.
 *   gate k    WAIT_REG_MEM (ME, memory, equal, RADV's poll interval 4) on gate label k for a value
 *             the CPU writes, then PFP_SYNC_ME (the SDK's ariel_cmd_wait_eop wait, cmdbuf.c): the
 *             CP holds there, the PFP too, until the worker opens it (a rendering wait). The gate
 *             labels are a GTT BO of their own mapped for the GPU with AMDGPU_VM_MTYPE_UC, past
 *             the GL2, as RADV maps a host-set VkEvent on GFX9+ (mesa radv_event.c
 *             RADEON_FLAG_GL2_BYPASS, radv_amdgpu_bo.c): with the labels heap's mapping the CP
 *             never saw the CPU's write (20261108-082734-system: the ring timed out at the gate).
 *   stamps    (sdk/PROPOSAL-gpu-frame-time.md 1A, as amended) the GPU counter written by the
 *             system's IBs only, RADV's timestamp words (cmdbuf.h ariel_cmd_write_timestamp): an IB
 *             of its own before the preamble and one after the last IB, bottom of pipe; in each
 *             mark, bottom of pipe before its signal; in each gate, bottom of pipe before the wait
 *             and top of pipe after PFP_SYNC_ME. The worker splits the busy time at the flips
 *             (agc_submit.c).
 *   submit    one amdgpu submission of the IBs on GFX ring 0, as tests/agc/agc_cs --odd-ib measured
 *             (20261108-064341-part2: a second IB at 16 mod 32 bytes runs to its last dword).
 *   trace i   (ARIEL_SUBMIT_TRACE=1) WRITE_DATA of a value to the trace label, confirmed, when the
 *             CP's ME reaches it (sid.h WRITE_DATA, cmdbuf.h): which packet the CP got to; after a
 *             dispatch, CS_PARTIAL_FLUSH first (compute.h): whether that dispatch finished.
 *   wb        (sdk/PROPOSAL-compute-queue/amendment-3.md) the GL2 write-back job a queue's worker
 *             hands over while a wait it carries on the CPU misses: one IB, ACQUIRE_MEM over all
 *             memory (ariel_cmd_acquire_mem_all: the kernel's gfx_v10_0_emit_mem_sync layout, COHER_SIZE_HI
 *             0x00ffffff; the dword order as Mesa 26.2.6 ac_cmdbuf_cp.c:402-427; dword 1 0: on the graphics ring ENGINE_SEL 0,
 *             the PFP, as the kernel's gfx_v10_0_emit_mem_sync writes it on both ring types) with
 *             GCR_CNTL GL2_WB | GLM_WB | GLM_INV (0x8030), RADV's RADV_CMD_FLAG_WB_L2 on gfx10
 *             (radv_cs.c:72-85: "GLM doesn't support WB alone"; bits cmdbuf.h ACQUIRE_GCR_*). The
 *             kernel's fence after it writes the GL2 back too (gfx_v10_0_ring_emit_fence). Board:
 *             20261207-223222/-223242-system-labelvis, a compute job with this packet (or only the
 *             compute preamble's ACQUIRE_MEM) made a write left dirty in the GL2 visible to the CPU
 *             0.11-0.29 ms after its hand-over, 20 of 20 each. On the graphics ring: one IB of the
 *             graphics context; on a title queue: one IB of that queue's context. Since amendment 4
 *             (G4-A, below "The system's own VM") every write-back goes from a VM of the system's
 *             own on its compute ring; these two IBs are the fallback when that VM cannot be made.
 *
 * GDS: a PS5 title uses the global data share itself (title A's first dispatch writes it: shader
 * 0525, `ds_write_b32 .. gds` with m0 = 0xC000; two more of its shaders read it). Under amdgpu a
 * job's GDS window (GDS_VMID0_BASE / SIZE of its VMID) is 0 unless the submission's BO list holds
 * a BO of the GDS domain (linux gfx_v10_0.c gfx_v10_0_init_gds_vmid, gfx_v10_0_ring_emit_gds_switch;
 * amdgpu_cs.c amdgpu_job_set_resources(list->gds_obj); amdgpu_bo_list.c). Such a BO cannot be
 * VM_ALWAYS_VALID (amdgpu_gem.c). Ariel gives the title the whole GDS (gds_total_size, 64 KiB on
 * GFX10: gfx_v10_0_set_gds_init), in one BO list used by every submission of the title's.
 *
 * VGT_HS_OFFCHIP_PARAM is built from sceAgcDriverSetHsOffchipParam(a, b) as b = OFFCHIP_BUFFERING
 * (bits 0-8) and a = OFFCHIP_GRANULARITY (bits 9-10), mesa gfx10.json; which argument is which
 * field is inferred from title A's wrapper (research/libSceAgcDriver-spec/events-and-rings.md), not known.
 */
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <xf86drm.h>

#include "ariel/cmdbuf.h"
#include "ariel/compute.h"
#include "ariel/device.h"
#include "ariel/draw.h"
#include "ariel/heap.h"
#include "agc_private.h"
#include "gpu_alloc_log.h"
#include "process.h"

#define TIMEOUT_DEFAULT_NS 2000000000ull

static bool g_up;
static amdgpu_bo_handle g_gds;
static amdgpu_bo_list_handle g_list;
static struct ariel_heap g_ibs, g_labels;
static struct ariel_gfx_device g_gfx;
static struct ariel_alloc g_pre, g_trace_word, g_traces[AGC_MAX_IBS];
/* GPU time per frame (sdk/PROPOSAL-gpu-frame-time.md, agc_private.h AGC_STAMP_*): the stamps of the
 * submission in flight, 64-bit GPU counter values, and the IBs of its start and end stamps (g_stamps:
 * those two; a mark's and a gate's lie in the words of its slot) */
static struct ariel_alloc g_stamps, g_stamp_ibs[2];
/* the GL2 write-back job's IB on the graphics ring (wb above) */
static struct ariel_alloc g_wb;
static unsigned g_wb_dw;
#define WB_GCR (ACQUIRE_GCR_GL2_WB(1) | ACQUIRE_GCR_GLM_WB(1) | ACQUIRE_GCR_GLM_INV(1))

/* the write-back IB (wb above) into `a`, padded to pad_dw; 0 or -8 (agc_private.h; also
 * system/label_vis_probe.c's l2vm and l2vmblk) */
int ariel_agc_wb_build(const struct ariel_alloc *a, unsigned pad_dw, unsigned *dw)
{
	struct ariel_cmdbuf cb;
	ariel_cmd_begin(&cb, a);
	if (!ariel_cmd_acquire_mem_all(&cb, WB_GCR))
		return -8;
	int n = ariel_cmd_end(&cb, pad_dw);
	if (n < 0)
		return -8;
	*dw = (unsigned)n;
	return 0;
}
/* the system's GPU memory is set up and carved by the graphics worker and by each compute queue's
 * worker, whichever comes first: one lock over up(), decompress_up(), cq_up() and more() */
static pthread_mutex_t g_mem_lock = PTHREAD_MUTEX_INITIALIZER;

/*
 * The slots of a submission's cuts (agc_private.h AGC_SMALL_CUTS): slot k has a mark IB, on the
 * graphics ring a gate IB, a 64-byte word block (the mark's label at 0; the stamps of the mark, before
 * the gate and after it at 8, 16, 24) and a 64-byte gate label. They come in banks: bank 0 slots
 * 0-15, bank b the slots from 16 << (b - 1), as many again, so every bank doubles the slots and none
 * already given moves. A bank is made by the queue's worker at the first cut that needs it and kept.
 * The gates' labels are a BO of their own, uncached for the GPU (above).
 */
#define SLOT_BANKS 16u
_Static_assert(AGC_SMALL_CUTS << (SLOT_BANKS - 1u) == AGC_MAX_SLOTS, "the banks hold AGC_MAX_SLOTS slots");
struct bank {
	bool up;
	struct ariel_alloc ibs, words;  /* the marks' IBs (256 bytes each), then the gates'; the word blocks */
	unsigned n;
	amdgpu_bo_handle gate_bo;
	amdgpu_va_handle gate_vah;
	uint64_t gate_va;
	uint8_t *gate_cpu;
};
static struct bank g_bank[SLOT_BANKS];

/* a compute queue of the title's ("The title's compute queues" below) */
struct cq {
	bool up;
	amdgpu_context_handle ctx;
	struct ariel_alloc pre, wb;
	struct bank bank[SLOT_BANKS];
	unsigned pre_dw, pad_dw, wb_dw;
};
static struct cq g_cq[AGC_CQ_END - AGC_CQ_FIRST];
static struct cq *cq_up(uint32_t queue, int *err);

static unsigned bank_of(unsigned k, unsigned *i)
{
	unsigned b = k < AGC_SMALL_CUTS ? 0u : 32u - (unsigned)__builtin_clz(k / AGC_SMALL_CUTS);
	*i = b ? k - (AGC_SMALL_CUTS << (b - 1u)) : k;
	return b;
}

/* slot k's bank when it is made (no lock: a stop's open_gate and the worker's polls), else NULL */
static struct bank *bank_at(struct bank *banks, unsigned k, unsigned *i)
{
	if (k >= AGC_MAX_SLOTS)
		return NULL;
	struct bank *b = &banks[bank_of(k, i)];
	return __atomic_load_n(&b->up, __ATOMIC_ACQUIRE) ? b : NULL;
}

/* 256 bytes of a bank's or another alloc's IB memory as an alloc of its own */
static struct ariel_alloc ib_mem(const struct ariel_alloc *a, unsigned i)
{
	return (struct ariel_alloc){ a->va + i * 256u, (uint8_t *)a->cpu + i * 256u, a->offset + i * 256u, 256 };
}

/*
 * Memory that grows with what the title submits (the banks past the first, cmd_ib's IBs): pieces of
 * heaps of 2 MiB or more of the same two kinds as g_ibs and g_labels, a further heap when the last one
 * is full. Under g_mem_lock. The heaps live as long as the process.
 */
static struct ariel_heap *g_more[2];
static bool more(bool words, uint64_t bytes, struct ariel_alloc *a)
{
	struct ariel_heap **h = &g_more[words];
	if (*h && ariel_heap_alloc(*h, bytes, 256, a))
		return true;
	struct ariel_heap *to = calloc(1, sizeof *to);
	if (!to)
		return false;
	if (ariel_heap_create_va32(g_ariel.dev, to, words ? "agc-labels-more" : "agc-system-ibs-more",
				   words ? ARIEL_HEAP_GTT_READBACK : ARIEL_HEAP_GTT_UPLOAD, bytes, true)) {
		free(to);
		return false;
	}
	ariel_gpu_alloc_log(to->va, to->size, "GTT", words ? "more of the system's labels (cuts past 16 in one "
			    "submission, a compute buffer's saved runs), carved, not logged per piece" :
			    "more of the system's IBs (marks and gates past 16 in one submission, the calls of a long "
			    "buffer's runs, a compute buffer's registers), carved, not logged per piece");
	*h = to;
	return ariel_heap_alloc(to, bytes, 256, a);
}

/* slot k's bank, made at its first use; g_mem_lock not held. NULL and *err on failure */
static struct bank *bank_up(struct bank *banks, bool gates, unsigned k, unsigned *i, int *err)
{
	*err = -7;
	if (k >= AGC_MAX_SLOTS)
		return NULL;
	const unsigned at = bank_of(k, i);
	struct bank *b = &banks[at];
	if (__atomic_load_n(&b->up, __ATOMIC_ACQUIRE))
		return b;
	struct ariel_device *d = g_ariel.dev;
	*err = -5;
	b->n = at ? AGC_SMALL_CUTS << (at - 1u) : AGC_SMALL_CUTS;
	const uint64_t ib = b->n * (gates ? 512ull : 256ull), words = b->n * 64ull;
	pthread_mutex_lock(&g_mem_lock);
	bool ok = at ? more(false, ib, &b->ibs) && more(true, words, &b->words) :
		       ariel_heap_alloc(&g_ibs, ib, 256, &b->ibs) && ariel_heap_alloc(&g_labels, words, 256, &b->words);
	pthread_mutex_unlock(&g_mem_lock);
	if (!ok)
		return NULL;
	memset(b->words.cpu, 0, words);
	if (gates) {
		/* the gates' labels: GTT, always valid, mapped MTYPE_UC (above) */
		const uint64_t bytes = (words + 4095u) & ~4095ull;
		struct amdgpu_bo_alloc_request req = { .alloc_size = bytes, .phys_alignment = 4096,
						       .preferred_heap = AMDGPU_GEM_DOMAIN_GTT,
						       .flags = AMDGPU_GEM_CREATE_VM_ALWAYS_VALID };
		void *cpu = NULL;
		*err = -6;
		if (amdgpu_bo_alloc(d->dev, &req, &b->gate_bo) ||
		    amdgpu_va_range_alloc(d->dev, amdgpu_gpu_va_range_general, bytes, 4096, 0, &b->gate_va, &b->gate_vah,
					  AMDGPU_VA_RANGE_HIGH) ||
		    amdgpu_bo_va_op_raw(d->dev, b->gate_bo, 0, bytes, b->gate_va,
					AMDGPU_VM_PAGE_READABLE | AMDGPU_VM_PAGE_WRITEABLE | AMDGPU_VM_MTYPE_UC,
					AMDGPU_VA_OP_MAP) ||
		    amdgpu_bo_cpu_map(b->gate_bo, &cpu))
			return NULL;
		ariel_gpu_alloc_log(b->gate_va, bytes, "GTT", "the gates' labels (rendering waits), mapped MTYPE_UC");
		memset(cpu, 0, bytes);
		b->gate_cpu = cpu;
	}
	__atomic_store_n(&b->up, true, __ATOMIC_RELEASE);
	return b;
}
static unsigned g_pre_dw;
static bool g_pre_made;
static struct ariel_tess_rings g_pre_tf;        /* the rings the preamble holds (tf_base 0: none) */
static int g_pre_version = -2;                  /* the sceAgcInit version its internal defaults are of */

static int up_locked(void)
{
	if (g_up)
		return 0;
	struct ariel_device *d = g_ariel.dev;
	if (!d)
		return -1;
	if (ariel_gfx_device_init(&g_gfx, d))
		return -2;
	if (ariel_heap_create_va32(d, &g_ibs, "agc-system-ibs", ARIEL_HEAP_GTT_UPLOAD, 2u << 20, true))
		return -3;
	/* the heaps are carved in pieces (below, cq_up, decompress_up, lib_mem): one line each for the
	 * whole heap, none per piece (gpu_alloc_log.h) */
	ariel_gpu_alloc_log(g_ibs.va, g_ibs.size, "GTT", "the system's IB heap agc-system-ibs (the preamble, marks, "
			    "gates, trace and stamp IBs, the GL2 write-back IB; the compute queues' preambles and marks, "
			    "the DCC pass's IBs, libSceAgc's defaults list), carved, not logged per piece");
	if (ariel_heap_create_va32(d, &g_labels, "agc-labels", ARIEL_HEAP_GTT_READBACK, 2u << 20, true))
		return -4;
	ariel_gpu_alloc_log(g_labels.va, g_labels.size, "GTT", "the system's label heap agc-labels (the marks' and "
			    "trace labels, the GPU time's stamps; the compute queues' labels, the DCC pass's words, "
			    "libSceAgc's context-state label), carved, not logged per piece");
	/* 256-byte IB starts, as mesa gives the CP */
	if (!ariel_heap_alloc(&g_ibs, 4096, 256, &g_pre))
		return -5;
	for (unsigned k = 0; k < AGC_MAX_IBS; k++)
		if (!ariel_heap_alloc(&g_ibs, 256, 256, &g_traces[k]))
			return -5;
	if (!ariel_heap_alloc(&g_labels, 64, 256, &g_trace_word))
		return -5;
	/* the GPU time's stamps and the two IBs of the start and end stamps */
	if (!ariel_heap_alloc(&g_labels, 16, 256, &g_stamps) ||
	    !ariel_heap_alloc(&g_ibs, 256, 256, &g_stamp_ibs[0]) || !ariel_heap_alloc(&g_ibs, 256, 256, &g_stamp_ibs[1]))
		return -5;
	memset(g_stamps.cpu, 0, 16);
	memset(g_trace_word.cpu, 0, 64);
	if (!ariel_heap_alloc(&g_ibs, 256, 256, &g_wb) || ariel_agc_wb_build(&g_wb, d->ib_pad_dw, &g_wb_dw))
		return -5;
	struct amdgpu_gds_resource_info gi;
	memset(&gi, 0, sizeof gi);
	int r = amdgpu_query_gds_info(d->dev, &gi);
	if (!r && gi.gds_total_size) {
		struct amdgpu_bo_alloc_request req = { .alloc_size = gi.gds_total_size, .phys_alignment = 4,
						       .preferred_heap = AMDGPU_GEM_DOMAIN_GDS };
		r = amdgpu_bo_alloc(d->dev, &req, &g_gds);
		if (!r) {
			ariel_gpu_alloc_log(0, gi.gds_total_size, "GDS", "the title's global data share, in the BO list "
					    "of every title submission");
			r = amdgpu_bo_list_create(d->dev, 1, &g_gds, NULL, &g_list);
		}
	}
	printf("[agcdriver] GDS: total %u bytes (gfx partition %u, compute %u): %s\n", gi.gds_total_size,
	       gi.gds_gfx_partition_size, gi.compute_partition_size,
	       g_list ? "the whole of it in every title submission's BO list" : "NOT given to the title");
	if (!g_list)
		printf("[agcdriver] GDS: the query or the allocation failed (%d): a title shader that uses GDS will "
		       "not finish\n", r);
	__atomic_store_n(&g_up, true, __ATOMIC_RELEASE);
	printf("[agcdriver] the system's submission memory: IBs at %#" PRIx64 ", labels at %#" PRIx64 "\n",
	       g_ibs.va, g_labels.va);
	return 0;
}

static int up(void)
{
	pthread_mutex_lock(&g_mem_lock);
	int r = up_locked();
	pthread_mutex_unlock(&g_mem_lock);
	return r;
}

static unsigned g_dec_n;                 /* the DCC decompress passes of the job being made (below) */

static int preamble(struct agc_ib *ib)
{
	int r = up();
	if (r)
		return r;
	uint64_t base;
	uint32_t size, hs[2];
	ariel_agc_tf_ring(&base, &size);
	ariel_agc_hs_offchip(hs);
	struct ariel_tess_rings tf = { 0, 0, 0 };
	if (base) {
		if (hs[0] > 3u || hs[1] > 0x1ffu)
			ariel_stop("sceAgcDriverSubmitDcb: the off-chip parameters do not fit VGT_HS_OFFCHIP_PARAM "
				   "(granularity 0-3, buffering 0-0x1ff)\n");
		if (ariel_gpu_range(base, size) != 1)
			ariel_stop("sceAgcDriverSubmitDcb: the tessellation factor ring is not in direct memory\n");
		tf = (struct ariel_tess_rings){ base, size, hs[1] | hs[0] << 9 };
	}
	int version = ariel_agc_init_version();
	if (!g_pre_made || memcmp(&tf, &g_pre_tf, sizeof tf) || version != g_pre_version) {
		struct ariel_cmdbuf cb;
		ariel_cmd_begin(&cb, &g_pre);
		if (!ariel_cmd_gfx_system_preamble(&cb, &g_gfx, base ? &tf : NULL))
			ariel_stop("sceAgcDriverSubmitDcb: the tessellation rings are outside the preamble's limits "
				   "(256-byte aligned base, at most 0xffff dwords)\n");
		/* the internal register defaults of the title's sceAgcInit version (agc_submit.c;
		 * sdk/PROPOSAL-htile-surface.md 2B and amendment 1): after the preamble's own writes */
		unsigned kn[3];
		int k = ariel_agc_internal_regs(&cb, version, false, kn);
		if (k < 0 || !ariel_agc_pixel_pipe_stat(&cb, g_ariel.dev->info.enabled_rb_pipes_mask))
			return -6;
		int dw = ariel_cmd_end(&cb, g_ariel.dev->ib_pad_dw);
		if (dw < 0)
			return -6;
		g_pre_dw = (unsigned)dw;
		g_pre_tf = tf;
		g_pre_version = version;
		g_pre_made = true;
		printf("[agcdriver] the system's preamble: %u dwords; TF ring %#" PRIx64 " %#x bytes, "
		       "VGT_HS_OFFCHIP_PARAM %#x\n", g_pre_dw, tf.tf_base, tf.tf_size, tf.hs_offchip_param);
		if (version < 0)
			printf("[agcdriver] the internal defaults: none written (no sceAgcInit yet)\n");
		else if (!k)
			printf("[agcdriver] the internal defaults: none written (no table for sceAgcInit version %d "
			       "in Ariel)\n", version);
		else
			printf("[agcdriver] the internal defaults of version %d: %u context, %u SH, %u uconfig "
			       "registers after the preamble\n", version, kn[0], kn[1], kn[2]);
	}
	*ib = (struct agc_ib){ g_pre.va, g_pre_dw };
	g_dec_n = 0;                    /* each graphics job starts with it: no pass yet */
	return 0;
}

/* the start stamp's IB (bottom of pipe: written once the earlier work on the ring is done, the Mesa
 * overlay's gpu_timing form, so another process's work still in the pipe is not counted), or the end
 * stamp's. The start's zeroes both; a mark's and a gate's stamps are zeroed as their IB is made (the
 * previous submission's fence was reached: none is still to come) */
static int stamp_ib(bool end, struct agc_ib *ib)
{
	int r = up();
	if (r)
		return r;
	if (!end)
		memset(g_stamps.cpu, 0, 16);
	struct ariel_cmdbuf cb;
	ariel_cmd_begin(&cb, &g_stamp_ibs[end]);
	if (!ariel_cmd_write_timestamp(&cb, g_stamps.va + (end ? AGC_STAMP_END : AGC_STAMP_START) * 8u, ARIEL_TS_BOTTOM_OF_PIPE))
		return -8;
	int dw = ariel_cmd_end(&cb, g_ariel.dev->ib_pad_dw);
	if (dw < 0)
		return -8;
	*ib = (struct agc_ib){ g_stamp_ibs[end].va, (uint32_t)dw };
	return 0;
}

static uint64_t stamp(unsigned slot)
{
	if (!__atomic_load_n(&g_up, __ATOMIC_ACQUIRE))
		return 0;
	const uint8_t *at = (const uint8_t *)g_stamps.cpu + slot * 8u;
	if (slot > AGC_STAMP_END) {     /* AGC_STAMP_MARK(k), _GATE_BEFORE(k), _GATE_AFTER(k) in this order */
		unsigned i;
		const struct bank *b = bank_at(g_bank, (slot - 2u) / 3u, &i);
		if (!b)
			return 0;
		at = (const uint8_t *)b->words.cpu + i * 64u + 8u + (slot - 2u) % 3u * 8u;
	}
	uint64_t t = *(const volatile uint64_t *)(const void *)at;
	return t ? ariel_gpu_ticks_to_ns(g_ariel.dev, t) : 0;
}

static int mark(unsigned k, uint32_t value, struct agc_ib *ib)
{
	unsigned i;
	int r = up();
	struct bank *b = r ? NULL : bank_up(g_bank, true, k, &i, &r);
	if (!b)
		return r;
	const struct ariel_alloc mem = ib_mem(&b->ibs, i);
	const uint64_t word = b->words.va + i * 64u;
	*(volatile uint64_t *)(void *)((uint8_t *)b->words.cpu + i * 64u + 8u) = 0;
	struct ariel_cmdbuf cb;
	ariel_cmd_begin(&cb, &mem);
	/* the GPU time's stamp first (sdk/PROPOSAL-gpu-frame-time.md): both are end-of-pipe releases,
	 * which retire in order, so the stamp is in memory before the label is */
	if (!ariel_cmd_write_timestamp(&cb, word + 8u, ARIEL_TS_BOTTOM_OF_PIPE) || !ariel_cmd_signal(&cb, word, value))
		return -8;
	int dw = ariel_cmd_end(&cb, g_ariel.dev->ib_pad_dw);
	if (dw < 0)
		return -8;
	*ib = (struct agc_ib){ mem.va, (uint32_t)dw };
	return 0;
}

static uint32_t label(unsigned k)
{
	unsigned i;
	const struct bank *b = bank_at(g_bank, k, &i);
	return b ? *(const volatile uint32_t *)(const void *)((const uint8_t *)b->words.cpu + i * 64u) : 0;
}

/* an IB of the system's holding agc_submit.c's words (agc_private.h cmd_ib): one per queue, its memory
 * doubled when they do not fit (the smaller one stays carved) */
static int cmd_ib(uint32_t queue, const uint32_t *words, unsigned dw, struct agc_ib *ib)
{
	static struct ariel_alloc mem[1u + AGC_CQ_END - AGC_CQ_FIRST];
	unsigned pad = g_ariel.dev->ib_pad_dw;
	int r = up();
	if (r)
		return r;
	if (queue) {
		struct cq *q = cq_up(queue, &r);
		if (!q)
			return r;
		pad = q->pad_dw;
	}
	struct ariel_alloc *m = &mem[queue ? 1u + queue - AGC_CQ_FIRST : 0u];
	const uint64_t bytes = (dw + (uint64_t)pad) * 4u;
	if (m->size < bytes) {
		uint64_t to = m->size ? m->size : 4096u;
		while (to < bytes)
			to *= 2u;
		pthread_mutex_lock(&g_mem_lock);
		bool ok = more(false, to, m);
		pthread_mutex_unlock(&g_mem_lock);
		if (!ok)
			return -5;
	}
	struct ariel_cmdbuf cb;
	ariel_cmd_begin(&cb, m);
	uint32_t *p = ariel_cmd_reserve(&cb, dw);
	if (!p)
		return -8;
	memcpy(p, words, dw * 4ull);
	int n = ariel_cmd_end(&cb, pad);
	if (n < 0)
		return -8;
	*ib = (struct agc_ib){ m->va, (uint32_t)n };
	return 0;
}

/* agc_private.h cq_save: the queue's IBs (256 bytes each) and the copies' memory, read by the CPU. A copy
 * that does not fit takes a new piece twice as large (the job's earlier copies stay in the old one,
 * which stays carved). The copy is widened to the DMA's 32 bytes (pm4.h DMA_DATA_COPY_ALIGN) at both
 * ends: never past the title's page. Without CP_SYNC: the compute engine always waits for the DMA
 * (mesa radv_cp_dma.c:67, "Only present for PFP/ME. MEC always sync") */
static int cq_save(uint32_t queue, bool first, const uint64_t va[2], const uint32_t bytes[2], struct agc_ib *ib,
		   uint32_t *cpu[2])
{
	static struct store {
		struct ariel_alloc ibs, mem;
		unsigned n;
		uint64_t at;
	} stores[AGC_CQ_END - AGC_CQ_FIRST];
	int r = 0;
	struct cq *q = cq_up(queue, &r);
	if (!q)
		return r;
	struct store *s = &stores[queue - AGC_CQ_FIRST];
	uint64_t from[2], span[2];
	for (unsigned k = 0; k < 2; k++) {
		from[k] = va[k] & ~(uint64_t)(DMA_DATA_COPY_ALIGN - 1u);
		const uint64_t end = (va[k] + bytes[k] + DMA_DATA_COPY_ALIGN - 1u) & ~(uint64_t)(DMA_DATA_COPY_ALIGN - 1u);
		span[k] = bytes[k] ? end - from[k] : 0;
	}
	const uint64_t need = span[0] + span[1];
	if (first)
		s->n = 0, s->at = 0;
	if (s->n == AGC_MAX_CQ_IBS)
		return -7;
	if (!s->ibs.size || s->mem.size - s->at < need) {
		uint64_t to = s->mem.size ? s->mem.size * 2u : 65536u;
		while (to < need)
			to *= 2u;
		pthread_mutex_lock(&g_mem_lock);
		bool ok = (s->ibs.size || more(false, AGC_MAX_CQ_IBS * 256u, &s->ibs)) && more(true, to, &s->mem);
		pthread_mutex_unlock(&g_mem_lock);
		if (!ok)
			return -5;
		s->at = 0;
	}
	const struct ariel_alloc mem = ib_mem(&s->ibs, s->n++);
	struct ariel_cmdbuf cb;
	ariel_cmd_begin(&cb, &mem);
	for (unsigned k = 0; k < 2; k++) {
		if (!bytes[k])
			continue;
		if (!ariel_cmd_copy(&cb, s->mem.va + s->at, from[k], span[k], false))
			return -8;
		cpu[k] = (uint32_t *)(void *)((uint8_t *)s->mem.cpu + s->at + (va[k] - from[k]));
		s->at += span[k];
	}
	int n = ariel_cmd_end(&cb, q->pad_dw);
	if (n < 0)
		return -8;
	*ib = (struct agc_ib){ mem.va, (uint32_t)n };
	return 0;
}

static int trace(unsigned i, uint32_t value, bool cs_flush, struct agc_ib *ib)
{
	int r = up();
	if (r)
		return r;
	if (i >= AGC_MAX_IBS)
		return -7;
	struct ariel_cmdbuf cb;
	ariel_cmd_begin(&cb, &g_traces[i]);
	if (cs_flush && !ariel_cmd_cs_partial_flush(&cb))
		return -8;
	uint32_t *p = ariel_cmd_reserve(&cb, 5);
	if (!p)
		return -8;
	uint64_t va = g_trace_word.va;
	p[0] = PM4_PKT3(PM4_OP_WRITE_DATA, 3);
	p[1] = WRITE_DATA_DST_SEL_MEM | WRITE_DATA_WR_CONFIRM;
	p[2] = (uint32_t)va;
	p[3] = (uint32_t)(va >> 32);
	p[4] = value;
	int dw = ariel_cmd_end(&cb, g_ariel.dev->ib_pad_dw);
	if (dw < 0)
		return -8;
	*ib = (struct agc_ib){ g_traces[i].va, (uint32_t)dw };
	return 0;
}

static uint32_t trace_label(void)
{
	return *(const volatile uint32_t *)g_trace_word.cpu;
}

static void trace_reset(void)
{
	if (!up())
		*(volatile uint32_t *)g_trace_word.cpu = 0;
}

static int submit(const struct agc_ib *ibs, unsigned n, uint64_t *seq)
{
	struct amdgpu_cs_ib_info info[AGC_MAX_IBS];
	if (!n || n > sizeof info / sizeof info[0])
		return -9;
	for (unsigned i = 0; i < n; i++)
		info[i] = (struct amdgpu_cs_ib_info){ .ib_mc_address = ibs[i].va, .size = ibs[i].dw };
	struct amdgpu_cs_request req = { .ip_type = AMDGPU_HW_IP_GFX, .ring = 0, .resources = g_list,
					 .number_of_ibs = n, .ibs = info };
	int r = amdgpu_cs_submit(g_ariel.dev->ctx, 0, &req, 1);
	if (r)
		return r;
	*seq = req.seq_no;
	return 0;
}

static int wait(uint64_t seq, uint64_t timeout_ns)
{
	return ariel_wait_gfx(g_ariel.dev, seq, timeout_ns ? timeout_ns : TIMEOUT_DEFAULT_NS);
}

static int gate(unsigned k, uint32_t value, struct agc_ib *ib)
{
	unsigned i;
	int r = up();
	struct bank *b = r ? NULL : bank_up(g_bank, true, k, &i, &r);
	if (!b)
		return r;
	const struct ariel_alloc mem = ib_mem(&b->ibs, b->n + i);
	const uint64_t word = b->words.va + i * 64u;
	memset((uint8_t *)b->words.cpu + i * 64u + 16u, 0, 16);
	struct ariel_cmdbuf cb;
	ariel_cmd_begin(&cb, &mem);
	/* the GPU time's stamps (sdk/PROPOSAL-gpu-frame-time.md): bottom of pipe before the wait (the
	 * work before the gate done), top of pipe after PFP_SYNC_ME (the CP past the gate) */
	if (!ariel_cmd_write_timestamp(&cb, word + 16u, ARIEL_TS_BOTTOM_OF_PIPE))
		return -8;
	uint32_t *p = ariel_cmd_reserve(&cb, 9);
	if (!p)
		return -8;
	uint64_t va = b->gate_va + i * 64u;
	p[0] = PM4_PKT3(PM4_OP_WAIT_REG_MEM, 5);
	p[1] = WAIT_REG_MEM_FUNC_EQUAL | WAIT_REG_MEM_SPACE_MEM;
	p[2] = (uint32_t)va;
	p[3] = (uint32_t)(va >> 32);
	p[4] = value;
	p[5] = 0xFFFFFFFFu;
	p[6] = 4;
	p[7] = PM4_PKT3(PM4_OP_PFP_SYNC_ME, 0);
	p[8] = 0;
	if (!ariel_cmd_write_timestamp(&cb, word + 24u, ARIEL_TS_TOP_OF_PIPE))
		return -8;
	int dw = ariel_cmd_end(&cb, g_ariel.dev->ib_pad_dw);
	if (dw < 0)
		return -8;
	*ib = (struct agc_ib){ mem.va, (uint32_t)dw };
	return 0;
}

/*
 * The DCC decompress pass (sdk/PROPOSAL-agc-runtime.md, amendment 1), RADV's on a graphics queue
 * (mesa radv_meta_fast_clear.c radv_process_color_image_layer(), op DCC_DECOMPRESS):
 *   - a CB flush before and after ("Flushing CB is required before/after {FMASK,DCC}_DECOMPRESS"):
 *     here the SDK's end-of-pipe wait, RELEASE_MEM CACHE_FLUSH_AND_INV_TS with the write-back GCR
 *     bits (CB / DB data and metadata flushed and invalidated, GL2 and GLM written back), then the
 *     CP waits for it (ariel_cmd_wait_eop(), cmdbuf.h);
 *   - one draw of 3 vertices over the whole target, its CB0 the title's own registers (struct
 *     agc_target), CB_COLOR_CONTROL MODE CB_DCC_DECOMPRESS (6, gfx10.json) with ROP3 COPY (0xCC,
 *     the SDK default state's 0x00CC0010 with MODE CB_NORMAL), CB_SHADER_MASK 0xF (radv_cmd_buffer.c
 *     radv_bind_fragment_output_state(): "CB_SHADER_MASK should be set to enable writes to all four
 *     channels of MRT0" with a custom blend mode), CB_TARGET_MASK 0xF (the pass's color write mask);
 *   - a pixel shader without exports: RADV's does nothing (radv_meta_nir_build_fs_noop()), and
 *     GFX10 "supports pixel shaders without exports by setting both the color and Z formats to
 *     SPI_SHADER_ZERO. The hw will skip export instructions if any are present"
 *     (radv_pipeline_graphics.c radv_needs_null_export_workaround()). ariel_shaderc does not build a
 *     shader with no output yet, so Phase 3's flat-color shader (tri_fs) runs with
 *     SPI_SHADER_COL_FORMAT and SPI_SHADER_Z_FORMAT 0; the vertex shader is Phase 3's triangle
 *     (tri_vs) with one triangle that covers the target ((-1,-1), (3,-1), (-1,3) in clip space);
 *   - then the DCC keys written uncompressed (0xFF bytes: RADV radv_init_dcc(.., DCC_UNCOMPRESSED)
 *     = 0xffffffff), by CP DMA, so that the title's next frame in this buffer does not read keys
 *     that no longer describe the data.
 * The display then scans the buffer out as SW_64KB_R_X without DCC.
 */
extern const unsigned char ariel_sys_tri_vs[], ariel_sys_tri_fs[];
extern const size_t ariel_sys_tri_vs_size, ariel_sys_tri_fs_size;
static struct ariel_heap g_code;
static struct ariel_vs g_dvs;
static struct ariel_ps g_dps;
/* a job's passes, in their order: pass i for the flip in slot g_dec_slot[i]. DEC_PASSES in one job: no
 * draw or dispatch may follow a pass in its buffer (agc_submit.c), so they are flips one after the
 * other of buffers drawn before; past it the run stops by name ("could not be made", -7) */
#define DEC_PASSES 16u
static struct ariel_alloc g_dec[DEC_PASSES], g_dec_words;
static unsigned g_dec_slot[DEC_PASSES];
static bool g_dec_up;

static int decompress_up_locked(void)
{
	if (g_dec_up)
		return 0;
	struct ariel_device *d = g_ariel.dev;
	char err[256];
	if (ariel_heap_create_va32(d, &g_code, "agc-system-code", ARIEL_HEAP_VRAM, 1u << 20, true))
		return -10;
	ariel_gpu_alloc_log(g_code.va, g_code.size, "VRAM", "the system's code heap agc-system-code (the DCC "
			    "decompress pass's shaders)");
	if (ariel_vs_load_blob(&g_dvs, d, &g_code, ariel_sys_tri_vs, ariel_sys_tri_vs_size, err, sizeof err) ||
	    ariel_ps_load_blob(&g_dps, d, &g_code, ariel_sys_tri_fs, ariel_sys_tri_fs_size, err, sizeof err)) {
		printf("[agcdriver] the DCC decompress pass's shaders: %s\n", err);
		return -11;
	}
	for (unsigned k = 0; k < DEC_PASSES; k++)
		if (!ariel_heap_alloc(&g_ibs, 8192, 256, &g_dec[k]))
			return -12;
	if (!ariel_heap_alloc(&g_labels, DEC_PASSES * 64u, 256, &g_dec_words))
		return -12;
	g_dec_up = true;
	printf("[agcdriver] the DCC decompress pass: shaders at %#" PRIx64 " (VS %u bytes, PS %u bytes)\n", g_code.va,
	       g_dvs.code_bytes, g_dps.code_bytes);
	return 0;
}

static int decompress_up(void)
{
	pthread_mutex_lock(&g_mem_lock);
	int r = decompress_up_locked();
	pthread_mutex_unlock(&g_mem_lock);
	return r;
}

static int decompress(unsigned slot, const struct agc_target *t, struct agc_ib *ib)
{
	int r = up();
	if (!r)
		r = decompress_up();
	if (r)
		return r;
	if (g_dec_n == DEC_PASSES || !t->width || !t->height || t->width > 16384 || t->height > 16384)
		return -7;
	const unsigned k = g_dec_n++;
	g_dec_slot[k] = slot;
	struct ariel_color_target rt;
	memset(&rt, 0, sizeof rt);
	rt.width = t->width;
	rt.height = t->height;
	memcpy(rt.cb, t->cb, sizeof rt.cb);             /* BASE .. FMASK_SLICE */
	rt.dcc_base = t->cb[13];
	rt.base_ext = t->base_ext;
	rt.cmask_base_ext = t->cmask_base_ext;
	rt.fmask_base_ext = t->fmask_base_ext;
	rt.dcc_base_ext = t->dcc_base_ext;
	rt.attrib2 = t->attrib2;
	rt.attrib3 = t->attrib3;
	static const float clip[6] = { -1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f };
	static const float color[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	const uint32_t zero2[2] = { 0, 0 }, mask = 0xFu, control = 0x00CC0060u;
	uint64_t word = g_dec_words.va + k * 64u;
	struct ariel_prim_state pst;
	struct ariel_cmdbuf cb;
	memset((uint8_t *)g_dec_words.cpu + k * 64u + 16u, 0, 24);
	ariel_cmd_begin(&cb, &g_dec[k]);
	bool ok = ariel_cmd_write_timestamp(&cb, word + 16u, ARIEL_TS_TOP_OF_PIPE);
	ok &= ariel_cmd_wait_eop(&cb, ARIEL_EVENT_CACHE_FLUSH_AND_INV_TS, ARIEL_GCR_RELEASE_WB, word);
	ok &= ariel_cmd_write_timestamp(&cb, word + 24u, ARIEL_TS_TOP_OF_PIPE);
	ok &= ariel_cmd_gfx_default_state(&cb, &g_gfx);
	ok &= ariel_cmd_set_color_target(&cb, 0, &rt);
	ok &= ariel_cmd_set_context_regs(&cb, R_CB_COLOR0_BASE + 11u * 4u, &t->cb[11], 2);    /* CLEAR_WORD0/1 */
	ok &= ariel_cmd_set_vs(&cb, &g_dvs);
	ok &= ariel_prim_state_init(&pst, &g_dvs, ARIEL_PRIM_TRILIST) && ariel_cmd_set_prim_state(&cb, &pst);
	ok &= ariel_cmd_set_ps(&cb, &g_dps);
	ok &= ariel_cmd_set_viewport(&cb, 0.0f, 0.0f, (float)t->width, (float)t->height, 0.0f, 1.0f);
	ok &= ariel_cmd_set_scissor(&cb, 0, 0, t->width, t->height);
	ok &= ariel_cmd_set_vs_args(&cb, &g_dvs, clip, sizeof clip);
	ok &= ariel_cmd_set_vertex_offset(&cb, &g_dvs, 0);
	ok &= ariel_cmd_set_ps_args(&cb, &g_dps, color, sizeof color);
	ok &= ariel_cmd_set_context_regs(&cb, R_SPI_SHADER_Z_FORMAT, zero2, 2);        /* Z, COL formats ZERO */
	ok &= ariel_cmd_set_context_regs(&cb, R_CB_SHADER_MASK, &mask, 1);
	ok &= ariel_cmd_set_render_target_mask(&cb, mask);
	ok &= ariel_cmd_set_context_regs(&cb, 0x28808u, &control, 1);                  /* CB_COLOR_CONTROL */
	ok &= ariel_cmd_draw_auto(&cb, 3);
	ok &= ariel_cmd_wait_eop(&cb, ARIEL_EVENT_CACHE_FLUSH_AND_INV_TS, ARIEL_GCR_RELEASE_WB, word + 4u);
	ok &= ariel_cmd_fill(&cb, t->dcc_va, t->dcc_bytes, 0xFFFFFFFFu, true);
	ok &= ariel_cmd_write_timestamp(&cb, word + 32u, ARIEL_TS_BOTTOM_OF_PIPE);
	if (!ok)
		return -13;
	int dw = ariel_cmd_end(&cb, g_ariel.dev->ib_pad_dw);
	if (dw < 0)
		return -13;
	*ib = (struct agc_ib){ g_dec[k].va, (uint32_t)dw };
	return 0;
}

/* where the GPU time of the pass before the flip in `slot` went, from its three GPU counter values: ns[0] from the CP reaching the
 * pass to the end of the flush before it (the title's work still in the pipe, then the flush),
 * ns[1] from there to the end of the pass (the draw, its flush, the key fill). 0 with both values
 * once all three were written (each was zeroed when the IB was made), -1 if one is missing. */
static int decompress_time(unsigned slot, uint64_t ns[2])
{
	unsigned k = 0;
	while (k < g_dec_n && g_dec_slot[k] != slot)
		k++;
	if (!g_dec_up || k == g_dec_n)
		return -1;
	const volatile uint64_t *ts = (const volatile uint64_t *)((const uint8_t *)g_dec_words.cpu + k * 64u + 16u);
	uint64_t a = ts[0], b = ts[1], c = ts[2];
	if (!a || !b || !c || b < a || c < b)
		return -1;
	ns[0] = ariel_gpu_ticks_to_ns(g_ariel.dev, b - a);
	ns[1] = ariel_gpu_ticks_to_ns(g_ariel.dev, c - b);
	return 0;
}

/* lock-free (ariel_agc_submit_open_gates runs in the loader's fault handler too): a gate exists only
 * once the memory is up */
static void open_gate(unsigned k, uint32_t value)
{
	unsigned i;
	struct bank *b = bank_at(g_bank, k, &i);
	if (!b)
		return;
	__atomic_store_n((uint32_t *)(void *)(b->gate_cpu + i * 64u), value, __ATOMIC_SEQ_CST);
	__sync_synchronize();
}

/*
 * The title's compute queues, option 1B of sdk/PROPOSAL-compute-queue/proposal.md (taken 2026-11-12: the KFD
 * probe's second queue hung the board). Each title queue (0x20..0x58) is an amdgpu context of its
 * own, made on its first buffer, submitting on AMDGPU_HW_IP_COMPUTE ring 0: one scheduler entity,
 * so the queue's buffers run in order; the kernel places each entity on one of its 8 compute
 * queues by load (linux v7.2.11 amdgpu_ctx.c:36-38, 455-470), so two title queues may share a
 * hardware queue (the deviation the proposal lists for 1B). Kept 2026-11-13 over the graphics-ring
 * fallback of the proposal's amendment 1: the board probe's outputs were the same on both paths
 * (docs/BOARD-FACTS/community-and-milestones.md, 20261113-133922-system-cq), so the fallback was removed (F2 A).
 *
 *   memory    every context of the file shares the file's VM: the title's memory, the system's IBs
 *             and labels are the same mappings as on the graphics ring. The GDS BO list is given
 *             too: the compute ring switches the job's GDS window as the graphics ring does
 *             (gfx_v10_0.c gfx_v10_0_ring_funcs_compute .emit_gds_switch). The kernel adds no
 *             order between the graphics ring and a compute context through that BO: a BO's
 *             fences are synced with AMDGPU_SYNC_NE_OWNER, owner the file's VM, and fences of the
 *             same owner are skipped (amdgpu_cs.c:1227-1238, amdgpu_sync.c:205-214), so a compute
 *             buffer waiting for a graphics label does not wait for the graphics job first.
 *   preamble  ACQUIRE_MEM over all memory (the submission's cache invalidate and write-back, as
 *             RADV's navi10 compute-queue preamble has one, tests/perf/radv_ref/cq_navi10_*), then
 *             ariel_cmd_compute_system_preamble() (compute.h, checked against RADV in
 *             tests/graphics/draw_ib_test section 13), then the COMPUTE_* SH registers of the internal
 *             register defaults of the title's sceAgcInit version (agc_submit.c
 *             ariel_agc_internal_regs; sdk/PROPOSAL-htile-surface.md amendment 1, A2 A). Made
 *             once per queue, at its first buffer (sceAgcInit comes before any submission).
 *   mark k    ariel_cmd_signal() into the queue's own label k: RELEASE_MEM CACHE_FLUSH_AND_INV_TS
 *             with the GL2 / GLM write-back, the form of the kernel's own fence on the compute ring
 *             (gfx_v10_0.c gfx_v10_0_ring_emit_fence, shared by both ring types).
 *   submit    one amdgpu submission of the IBs on the queue's context; the IB padding from the
 *             compute IP's ib_size_alignment (at least the graphics padding).
 *   wait      that context's fence on COMPUTE ring 0.
 * No gate (rendering wait) is written for a compute queue: the compute walk lets none through
 * (agc_submit.c); when one is, its WAIT_REG_MEM goes without PFP_SYNC_ME (the MEC has no PFP).
 */

static struct cq *cq_up(uint32_t queue, int *err)
{
	*err = -14;
	if (queue < AGC_CQ_FIRST || queue >= AGC_CQ_END)
		return NULL;
	struct cq *q = &g_cq[queue - AGC_CQ_FIRST];
	if (__atomic_load_n(&q->up, __ATOMIC_ACQUIRE)) {        /* the worker's polls: no lock */
		*err = 0;
		return q;
	}
	pthread_mutex_lock(&g_mem_lock);
	int r = up_locked();
	if (r || q->up) {
		pthread_mutex_unlock(&g_mem_lock);
		*err = r;
		return r ? NULL : q;
	}
	struct ariel_device *d = g_ariel.dev;
	struct drm_amdgpu_info_hw_ip ip;
	memset(&ip, 0, sizeof ip);
	r = amdgpu_query_hw_ip_info(d->dev, AMDGPU_HW_IP_COMPUTE, 0, &ip);
	if (r || !ip.available_rings) {
		printf("[agcdriver] queue %#x: the kernel offers no compute ring (%d, rings mask %#x)\n", queue, r,
		       ip.available_rings);
		goto fail;
	}
	q->pad_dw = d->ib_pad_dw;
	if (ip.ib_size_alignment / 4 > q->pad_dw)
		q->pad_dw = ip.ib_size_alignment / 4;
	bool ok = ariel_heap_alloc(&g_ibs, 1024, 256, &q->pre) && ariel_heap_alloc(&g_ibs, 256, 256, &q->wb) && !ariel_agc_wb_build(&q->wb, q->pad_dw, &q->wb_dw);
	if (!ok) {
		printf("[agcdriver] queue %#x: the system's submission memory is full\n", queue);
		goto fail;
	}
	struct ariel_cmdbuf cb;
	ariel_cmd_begin(&cb, &q->pre);
	ok = ariel_cmd_acquire_mem_all(&cb, ARIEL_GCR_ACQUIRE_ALL) && ariel_cmd_compute_system_preamble(&cb, &g_gfx);
	int version = ariel_agc_init_version();
	unsigned kn[3];
	int k = ok ? ariel_agc_internal_regs(&cb, version, true, kn) : -1;
	int dw = k >= 0 ? ariel_cmd_end(&cb, q->pad_dw) : -1;
	if (dw < 0)
		goto fail;
	q->pre_dw = (unsigned)dw;
	if ((r = amdgpu_cs_ctx_create(d->dev, &q->ctx))) {
		printf("[agcdriver] queue %#x: the kernel refused a context (%d)\n", queue, r);
		goto fail;
	}
	__atomic_store_n(&q->up, true, __ATOMIC_RELEASE);
	pthread_mutex_unlock(&g_mem_lock);
	printf("[agcdriver] queue %#x: an amdgpu context of its own on compute ring 0 (rings mask %#x, IB padding %u "
	       "dwords); compute preamble %u dwords\n", queue, ip.available_rings, q->pad_dw, q->pre_dw);
	if (k > 0)
		printf("[agcdriver] queue %#x: the internal defaults of version %d: %u COMPUTE_* SH registers after "
		       "the compute preamble\n", queue, version, kn[1]);
	else
		printf("[agcdriver] queue %#x: the internal defaults: none written (sceAgcInit version %d)\n", queue,
		       version);
	return q;
fail:
	pthread_mutex_unlock(&g_mem_lock);
	*err = -15;
	return NULL;
}

static int cq_preamble(uint32_t queue, struct agc_ib *ib)
{
	int r;
	struct cq *q = cq_up(queue, &r);
	if (!q)
		return r;
	*ib = (struct agc_ib){ q->pre.va, q->pre_dw };
	return 0;
}

static int cq_mark(uint32_t queue, unsigned k, uint32_t value, struct agc_ib *ib)
{
	int r;
	unsigned i;
	struct cq *q = cq_up(queue, &r);
	struct bank *b = q ? bank_up(q->bank, false, k, &i, &r) : NULL;
	if (!b)
		return r;
	const struct ariel_alloc mem = ib_mem(&b->ibs, i);
	struct ariel_cmdbuf cb;
	ariel_cmd_begin(&cb, &mem);
	if (!ariel_cmd_signal(&cb, b->words.va + i * 64u, value))
		return -8;
	int dw = ariel_cmd_end(&cb, q->pad_dw);
	if (dw < 0)
		return -8;
	*ib = (struct agc_ib){ mem.va, (uint32_t)dw };
	return 0;
}

static uint32_t cq_label(uint32_t queue, unsigned k)
{
	int r;
	struct cq *q = cq_up(queue, &r);
	unsigned i;
	const struct bank *b = q ? bank_at(q->bank, k, &i) : NULL;
	return b ? *(const volatile uint32_t *)(const void *)((const uint8_t *)b->words.cpu + i * 64u) : 0;
}

static int cq_submit(uint32_t queue, const struct agc_ib *ibs, unsigned n, uint64_t *seq)
{
	int r;
	struct cq *q = cq_up(queue, &r);
	if (!q)
		return r;
	struct amdgpu_cs_ib_info info[AGC_MAX_IBS];
	if (!n || n > sizeof info / sizeof info[0])
		return -9;
	for (unsigned i = 0; i < n; i++)
		info[i] = (struct amdgpu_cs_ib_info){ .ib_mc_address = ibs[i].va, .size = ibs[i].dw };
	struct amdgpu_cs_request req = { .ip_type = AMDGPU_HW_IP_COMPUTE, .ring = 0,
					 .resources = g_list, .number_of_ibs = n, .ibs = info };
	if ((r = amdgpu_cs_submit(q->ctx, 0, &req, 1)))
		return r;
	*seq = req.seq_no;
	return 0;
}

static int cq_wait(uint32_t queue, uint64_t seq, uint64_t timeout_ns)
{
	int r;
	struct cq *q = cq_up(queue, &r);
	if (!q)
		return r;
	struct amdgpu_cs_fence f ={ .context = q->ctx, .ip_type = AMDGPU_HW_IP_COMPUTE, .ip_instance = 0, .ring = 0,
				     .fence = seq };
	uint32_t expired = 0;
	if ((r = amdgpu_cs_query_fence_status(&f, timeout_ns ? timeout_ns : TIMEOUT_DEFAULT_NS, 0, &expired)))
		return r;
	return expired ? 0 : 1;
}

/*
 * The system's own VM (sdk/PROPOSAL-compute-queue/amendment-4.md, G4-A, approved 2026-12-08). Run
 * screen2 stopped with a write-back handed over on the title's VM whose fence never signaled
 * (inferred: held by the scheduler behind a dependency of that VM, amendment 3 "Run screen2"). A
 * command submission waits for its VM's page-table update and for other owners' fences on every
 * BO it locks, the root page directory included (Linux v6.18 amdgpu_cs.c:1165-1173, :1202-1229,
 * :908); a VM with none of the title's BOs has none of those dependencies. Each DRM file has its
 * own VM (amdgpu_driver_open_kms, amdgpu_vm_init), so the render node is opened a second time,
 * with its own libdrm handle (amdgpu_device_initialize2 with deduplicate_device false: libdrm
 * amdgpu_device.c, as system/label_vis_probe.c's l2vm case cites it), one context and one 4 KiB
 * GTT BO holding the write-back IB (ariel_agc_wb_build, padded for the compute ring), always valid
 * in that VM (no BO list), as the probe's heap was. Board, that path with that IB:
 * captures/20261208-172637-system-labelvis (l2vm) and -172702 (l2vmblk), VISIBLE 20 of 20 each,
 * 0.115-0.169 ms after the hand-over.
 *
 *   node      drmGetRenderDeviceNameFromFd(the title device's fd) (libdrm xf86drm.h:840 as installed
 *             in ariel-dev:f44, libdrm 2.4.134): the render node of the same GPU. Not the device's
 *             own node path: from the launcher the device is the lease fd it passed
 *             (ARIEL_DISPLAY_FD, sdk/src/device.c open_node), which has no path; and a render node
 *             needs no DRM authentication for the CS ioctl, a second primary-node file would (Linux
 *             drm_ioctl.c drm_ioctl_permit, DRM_AUTH; read, lines not checked). Whether the name resolves from a lease fd is
 *             not checked on the board: if not, the fallback below is taken and named.
 *   ring      COMPUTE ring 0 for every write-back, a graphics hold's too: the ring the board measured
 *             (l2vm, l2vmblk); graphics ring 0 is the one every title graphics job is handed to
 *             (submit above), where a write-back would queue behind a title job that waits on the
 *             GPU (inference: one ring's jobs run in order; amendment 3 "To decide" 4 for compute).
 *             The kernel places the context's compute entity on a compute ring by load (the cq
 *             comment below). Padding: the compute IP's ib_size_alignment of this device handle or
 *             the graphics padding, the larger (as cq_up).
 *   when      made at the first write-back (wb_vm), not at the device's start: a run whose holds
 *             never miss never opens it, and its cost (a VM's root page directory,
 *             a VMID while its job runs, Linux v6.18 amdgpu_ids.c:398) is paid only by a run that
 *             needs it (amendment 3, "costs nothing while no hold misses").
 *   failure   any step failing is printed once with the step and the error, what was made is
 *             released, and wb_vm answers the same error from then on (no retry: one would be an
 *             open() per ms of a hold). agc_submit.c then hands write-backs to the held queue as
 *             amendment 3 built them (passed on the board in run screen1), not to none: with no
 *             write-back a label left in the GL2 is never seen (the twelfth run's freeze).
 *   lifetime  as the title's device: opened O_CLOEXEC (not inherited by a program the title's
 *             process starts: posix_spawn, tts2_espeak.c, also closes every fd from 3), kept for the
 *             process's life (ariel_run.c never closes its device), no atfork (none for the device).
 * Submissions to its context are serialized by g_vm2_lock (one context, several workers); the
 * fence look takes no lock.
 */
static pthread_mutex_t g_vm2_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_vm2_state;                         /* 0 not tried, 1 made, < 0 the step that failed */
static int g_vm2_fd = -1;
static amdgpu_device_handle g_vm2_dev;
static amdgpu_context_handle g_vm2_ctx;
static amdgpu_bo_handle g_vm2_bo;
static amdgpu_va_handle g_vm2_vah;
static uint64_t g_vm2_va;
static bool g_vm2_mapped, g_vm2_cpu;
static unsigned g_vm2_dw;
#define VM2_BYTES 4096u
#define VM2_PURPOSE "the GL2 write-back IB (amendment 4: its own DRM file, not the title's VM)"

static void vm2_drop(void)
{
	if (g_vm2_ctx)
		amdgpu_cs_ctx_free(g_vm2_ctx);
	if (g_vm2_cpu)
		amdgpu_bo_cpu_unmap(g_vm2_bo);
	if (g_vm2_mapped) {
		amdgpu_bo_va_op(g_vm2_bo, 0, VM2_BYTES, g_vm2_va, 0, AMDGPU_VA_OP_UNMAP);
		ariel_gpu_free_log_own_vm(g_vm2_va, VM2_BYTES, "GTT", VM2_PURPOSE);
	}
	if (g_vm2_vah)
		amdgpu_va_range_free(g_vm2_vah);
	if (g_vm2_bo)
		amdgpu_bo_free(g_vm2_bo);
	if (g_vm2_dev)
		amdgpu_device_deinitialize(g_vm2_dev);
	if (g_vm2_fd >= 0)
		close(g_vm2_fd);
	g_vm2_ctx = NULL, g_vm2_bo = NULL, g_vm2_vah = NULL, g_vm2_dev = NULL, g_vm2_fd = -1;
	g_vm2_mapped = g_vm2_cpu = false;
}

/* 0, or < 0 with the failed step in why */
static int vm2_make(char *why, size_t n)
{
	struct ariel_device *d = g_ariel.dev;
	if (!d)
		return snprintf(why, n, "no device"), -1;
	char *node = drmGetRenderDeviceNameFromFd(d->fd);
	if (!node)
		return snprintf(why, n, "no render node for the device's fd %d (drmGetRenderDeviceNameFromFd)", d->fd), -2;
	g_vm2_fd = open(node, O_RDWR | O_CLOEXEC);
	int e = errno;
	snprintf(why, n, "%s", node);
	free(node);
	if (g_vm2_fd < 0)
		return snprintf(why + strlen(why), n - strlen(why), ": open: %s", strerror(e)), -3;
	uint32_t maj = 0, min = 0;
	int r = amdgpu_device_initialize2(g_vm2_fd, false, &maj, &min, &g_vm2_dev);
	if (r || g_vm2_dev == d->dev)
		return snprintf(why + strlen(why), n - strlen(why), ": amdgpu_device_initialize2 %d, %s handle", r,
				g_vm2_dev == d->dev ? "the title device's" : "its own"), -4;
	struct drm_amdgpu_info_hw_ip ip;
	memset(&ip, 0, sizeof ip);
	r = amdgpu_query_hw_ip_info(g_vm2_dev, AMDGPU_HW_IP_COMPUTE, 0, &ip);
	if (r || !ip.available_rings)
		return snprintf(why + strlen(why), n - strlen(why), ": no compute ring (%d, mask %#x)", r,
				ip.available_rings), -5;
	unsigned pad = d->ib_pad_dw;
	if (ip.ib_size_alignment / 4 > pad)
		pad = ip.ib_size_alignment / 4;
	/* GTT, write-combined, always valid: the flags of an ARIEL_HEAP_GTT_UPLOAD heap (sdk/src/heap.c) */
	struct amdgpu_bo_alloc_request req = { .alloc_size = VM2_BYTES, .phys_alignment = 4096,
					       .preferred_heap = AMDGPU_GEM_DOMAIN_GTT,
					       .flags = AMDGPU_GEM_CREATE_CPU_GTT_USWC | AMDGPU_GEM_CREATE_VM_ALWAYS_VALID };
	void *cpu = NULL;
	if ((r = amdgpu_bo_alloc(g_vm2_dev, &req, &g_vm2_bo)))
		return snprintf(why + strlen(why), n - strlen(why), ": amdgpu_bo_alloc %d", r), -6;
	if ((r = amdgpu_va_range_alloc(g_vm2_dev, amdgpu_gpu_va_range_general, VM2_BYTES, 4096, 0, &g_vm2_va,
				       &g_vm2_vah, 0)))
		return snprintf(why + strlen(why), n - strlen(why), ": amdgpu_va_range_alloc %d", r), -6;
	if ((r = amdgpu_bo_va_op(g_vm2_bo, 0, VM2_BYTES, g_vm2_va, 0, AMDGPU_VA_OP_MAP)))
		return snprintf(why + strlen(why), n - strlen(why), ": amdgpu_bo_va_op %d", r), -6;
	g_vm2_mapped = true;
	ariel_gpu_alloc_log_own_vm(g_vm2_va, VM2_BYTES, "GTT", VM2_PURPOSE);
	if ((r = amdgpu_bo_cpu_map(g_vm2_bo, &cpu)))
		return snprintf(why + strlen(why), n - strlen(why), ": amdgpu_bo_cpu_map %d", r), -6;
	g_vm2_cpu = true;
	const struct ariel_alloc a = { g_vm2_va, cpu, 0, VM2_BYTES };
	if (ariel_agc_wb_build(&a, pad, &g_vm2_dw))
		return snprintf(why + strlen(why), n - strlen(why), ": the write-back IB does not fit"), -7;
	if ((r = amdgpu_cs_ctx_create(g_vm2_dev, &g_vm2_ctx)))
		return snprintf(why + strlen(why), n - strlen(why), ": amdgpu_cs_ctx_create %d", r), -8;
	printf("[agcdriver] the GL2 write-back's own VM (amendment 4): %s opened again (fd %d, its own DRM file and "
	       "libdrm handle), one context on compute ring 0 (IB padding %u dwords), the write-back IB of %u dwords "
	       "at %#" PRIx64 " in that VM\n", why, g_vm2_fd, pad, g_vm2_dw, g_vm2_va);
	return 0;
}

/* make the system's own VM once (agc_private.h wb_vm): 0 made, else the failed step, the same
 * answer every later call */
static int wb_vm(void)
{
	int s = __atomic_load_n(&g_vm2_state, __ATOMIC_ACQUIRE);
	if (s)
		return s == 1 ? 0 : s;
	pthread_mutex_lock(&g_vm2_lock);
	if (!g_vm2_state) {
		char why[256];
		why[0] = 0;
		int r = vm2_make(why, sizeof why);
		if (r) {
			vm2_drop();
			printf("[agcdriver] the GL2 write-back's own VM (amendment 4) could not be made (step %d): %s\n", r,
			       why);
		}
		__atomic_store_n(&g_vm2_state, r ? r : 1, __ATOMIC_RELEASE);
	}
	s = g_vm2_state;
	pthread_mutex_unlock(&g_vm2_lock);
	return s == 1 ? 0 : s;
}

/* the GL2 write-back job (wb above): from the system's own VM (AGC_WB_SYSTEM_VM, amendment 4), or
 * one IB on the graphics ring (queue 0) or on a title queue (amendment 3, the fallback) */
static int wb(uint32_t queue, uint64_t *seq)
{
	struct agc_ib ib;
	if (queue == AGC_WB_SYSTEM_VM) {
		if (__atomic_load_n(&g_vm2_state, __ATOMIC_ACQUIRE) != 1)
			return -17;
		struct amdgpu_cs_ib_info info = { .ib_mc_address = g_vm2_va, .size = g_vm2_dw };
		struct amdgpu_cs_request req = { .ip_type = AMDGPU_HW_IP_COMPUTE, .ring = 0, .number_of_ibs = 1,
						 .ibs = &info };
		pthread_mutex_lock(&g_vm2_lock);
		int r = amdgpu_cs_submit(g_vm2_ctx, 0, &req, 1);
		pthread_mutex_unlock(&g_vm2_lock);
		if (r)
			return r;
		*seq = req.seq_no;
		return 0;
	}
	if (!queue) {
		int r = up();
		if (r)
			return r;
		ib = (struct agc_ib){ g_wb.va, g_wb_dw };
		return submit(&ib, 1, seq);
	}
	int r;
	struct cq *q = cq_up(queue, &r);
	if (!q)
		return r;
	ib = (struct agc_ib){ q->wb.va, q->wb_dw };
	return cq_submit(queue, &ib, 1, seq);
}

/* its fence, looked at without blocking (1 ns: the waits above take 0 as their 2 s default) */
static int wb_done(uint32_t queue, uint64_t seq)
{
	if (queue == AGC_WB_SYSTEM_VM) {
		if (__atomic_load_n(&g_vm2_state, __ATOMIC_ACQUIRE) != 1)
			return -17;
		struct amdgpu_cs_fence f = { .context = g_vm2_ctx, .ip_type = AMDGPU_HW_IP_COMPUTE, .ip_instance = 0,
					     .ring = 0, .fence = seq };
		uint32_t expired = 0;
		int r = amdgpu_cs_query_fence_status(&f, 1, 0, &expired);
		return r ? r : expired ? 0 : 1;
	}
	return queue ? cq_wait(queue, seq, 1) : wait(seq, 1);
}

/* libSceAgc's own memory (agc_private.h struct agc_ctx_mem: the context-state label and the
 * defaults list), carved at the first sceAgcInit* from the same heaps as the system's labels and
 * IBs, in the high VA range: the title never maps there (kernel_direct.c), and agc_submit.c
 * accepts exactly these addresses in the packets that name them */
static int lib_mem(uint32_t bytes, bool gpu_writes, uint64_t *va, void **cpu)
{
	pthread_mutex_lock(&g_mem_lock);
	int r = up_locked();
	struct ariel_alloc a;
	if (!r && !ariel_heap_alloc(gpu_writes ? &g_labels : &g_ibs, bytes, 256, &a))
		r = -16;
	pthread_mutex_unlock(&g_mem_lock);
	if (r)
		return r;
	memset(a.cpu, 0, bytes);
	*va = a.va;
	*cpu = a.cpu;
	return 0;
}

static const struct agc_gpu_ops g_ops = { preamble, mark, label, submit, wait, trace, trace_label, trace_reset,
					  gate, open_gate, decompress, decompress_time,
					  cq_preamble, cq_mark, cq_label, cq_submit, cq_wait, stamp_ib, stamp, lib_mem,
					  wb, wb_done, wb_vm, cmd_ib, cq_save };

const struct agc_gpu_ops *ariel_agc_gpu(void)
{
	return &g_ops;
}
