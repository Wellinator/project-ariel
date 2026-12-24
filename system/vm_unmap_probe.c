// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board probe of the GPU-unmap cycle that held title D's compute buffer #19935
 * (TODO/part3-title-d.md, "Why #19935 did not start"; sdk/PROPOSAL-vm-unmap-sync/proposal.md,
 * "Steps and checks" 1-2; tests/plans/system-vmunmap.tests, one case per run, mode gfx-ok).
 *
 *   vm_unmap_probe map|unmap|none   one case on the GPU, judged against the kernel's mode
 *   vm_unmap_probe --selftest       the judge and its controls on synthetic results (no GPU)
 *
 * The cycle under test (linux v6.18.62, sourced in the TODO paragraph): a GEM_VA unmap's
 * page-table clear syncs to every submission of the VM (amdgpu_vm.c:1568-1585
 * amdgpu_vm_clear_freed, AMDGPU_SYNC_EQ_OWNER); a map made after it is an update queued behind
 * that clear on the VM's one SDMA entity (amdgpu_vm_sdma.c:45-48, 58) and becomes vm->last_update
 * (amdgpu_vm.c:1350-1351, always-valid BOs); the next CS depends on vm->last_update
 * (amdgpu_cs.c:1167-1205). So a compute submission made after "unmap + map" cannot start before a
 * graphics job already running finishes. An unmap with no map after it does not hold it (the
 * clear's fence goes to the root reservation as BOOKKEEP, amdgpu_vm_sdma.c:131-132).
 *
 * Everything goes the way a title's work goes (as system/cq_probe.c): the buffers are written with
 * Ariel's libSceAgc (agc_cb.c) into direct memory and handed over with sceAgcDriverSubmitDcb and
 * sceAgcDriverSubmitAcb on queue 0x20; the memory change is the title's own pattern:
 * sceKernelReserveVirtualRange fixed over mapped memory (kernel_direct.c reserve_over: the GPU
 * mapping goes by gpu_unmap, the GPU not waited for), then sceKernelMapDirectMemory fixed inside
 * that reservation (the new map; no mapping is left there to replace). sceKernelMunmap is not
 * used: when the probe was written it waited for an idle GPU first (wait_gpu_idle, removed by
 * sdk/PROPOSAL-vm-unmap-sync/proposal.md Amendment 1 on 2026-12-07).
 *
 * Labels, 64 bytes apart: S (graphics started), L (graphics waits for it), C (compute ran), E
 * (graphics ended). They lie where the CP is known to see a CPU write: the CP never saw one through
 * the labels heap's mapping and the ring timed out at the gate (agc_submit_gpu.c:22-25,
 * 20261108-082734-system), so Ariel's gate labels are a GTT BO mapped for the GPU with
 * AMDGPU_VM_MTYPE_UC, past the GL2 (agc_submit_gpu.c:121-134, as RADV maps a host-set VkEvent), and
 * the CPU opens a gate with a seq_cst store (agc_submit_gpu.c:516-521). The probe gives its labels
 * the same mapping. Not a BO of its own outside title memory: the walk refuses a WAIT_REG_MEM or
 * WRITE_DATA address that is not a title mapping and stops the run (agc_submit.c gpu(), :335-349,
 * kernel_direct.c ariel_gpu_range). So the labels are a 64 KiB direct block of their own, mapped
 * by sceKernelMapDirectMemory, whose GPU mapping the probe then makes again on the same BO, offset
 * and VA with AMDGPU_VM_MTYPE_UC (AMDGPU_VA_OP_UNMAP, then amdgpu_bo_va_op_raw MAP with
 * READABLE | WRITEABLE | MTYPE_UC, the gate's flags). The CPU side needs no change: a direct BO and
 * the gate BO are both GTT, VM_ALWAYS_VALID, without CPU_GTT_USWC (kernel_direct.c new_bo,
 * agc_submit_gpu.c:122-124), mapped through the DRM mmap offset. S, C and E move there too: whether
 * a GPU WRITE_DATA into the GL2-cached (default MTYPE) mapping reaches the CPU before the job ends
 * is not sourced, so the CPU polls only UC labels. All before the warm-up, so the remap's
 * page-table update is done before the timed part.
 * A scratch block A mapped fixed at VA X inside a reservation; a second block B for the `map` case.
 *
 * Graphics buffer: WRITE_DATA S = 1; a SET_SH_REG of COMPUTE_USER_DATA_0..1 = 0 (ends the buffer's
 * opening: agc_submit.c keeps_opening takes WRITE_DATA, NOP, waits, releases and the like as the
 * opening, any packet that sets register state ends it, so the wait after it is GW_AFTER_STATE and
 * stays on the GPU, "in its job under the 2 s stop"; test_agc_submit.c hw_acb uses the same
 * SET_SH_REG 0x240 for the same reason, with its control); WAIT_REG_MEM L >= 1 (function 5,
 * mesa sid.h:93 WAIT_REG_MEM_GREATER_OR_EQUAL; AnyPS5 6c1efc7 Execution/src/Pm4.cpp:599-613, as
 * agc_submit.c cites; title D's own compare, research/libSceAgcDriver-spec.md); WRITE_DATA E = 1.
 * Compute buffer: WRITE_DATA C = 1.
 * Cache policy 0 on every packet, as Ariel's gate wait (the SDK's WAIT_REG_MEM, sdk cmdbuf.c, sets
 * none). The warm-up hands over the case's graphics shape and releases it at once, the board test
 * of the labels' mapping before the timed part.
 *
 * One case: zero the labels; hand over the graphics buffer; the CPU polls S == 1 up to 500 ms (not
 * seen: the case judges nothing); a second thread makes the case's memory change and hands over the
 * compute buffer (`map`: a fixed reservation over X, then a fixed map of B at X; `unmap`: the
 * reservation only; `none`: nothing); the CPU polls C up to 800 ms from the thread's start and
 * notes whether C == 1 before the release, and E (graphics must still be held); it writes L = 1,
 * joins the thread, waits for both buffers. The memory change runs in that thread so that L is
 * released at 800 ms whatever the change or the hand-over does: every wait stays under Ariel's 2 s
 * stop. Outcome FREE: C written before the release; HELD: C written only after it. Not told apart:
 * a hold in the kernel's scheduler (the mechanism under test) from the compute worker's own CS
 * ioctl blocking on the CPU (agc_submit_gpu.c cq_submit, not timed here); the 6.18 sources show no
 * such CPU wait on this path (SDMA page-table updates, os/kernel/arielos.fragment:40), and the fix
 * under test removes either.
 *
 * Verdict. The kernel's mode: /sys/module/amdgpu/parameters/vm_unmap_explicit_sync (the draft patch,
 * sdk/PROPOSAL-vm-unmap-sync/0003-draft.diff: an int, 0444), absent or 0 = stock, 1 = explicit.
 * Pre-registered: stock: `map` HELD, `unmap` and `none` FREE; explicit: all three FREE. `none` is
 * the control that the probe sees compute run while graphics waits; on stock `map` HELD is the
 * defect seen, on the patch `map` FREE is the fix. One case per run: a run judges its case only.
 *
 * Exit (as cq_probe): 0 the case gave its expected outcome; 1 setup (device, memory, the mode file
 * unreadable or another value, usage); 3 a check failed (the outcome not the expected one, or the
 * case could not judge: S not seen, graphics not held, C or E never written, the memory change
 * refused or returned only after the release); 7 a stop by name ([stop]).
 */
#include <errno.h>
#include <getopt.h>
#include <inttypes.h>
#include <pthread.h>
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

#include "ariel/device.h"
#include "agc_private.h"
#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
static volatile uint32_t *g_s, *g_l, *g_c, *g_e;
/* A stop (the walk's bad(), reserve_over's refused unmap) may come while graphics waits on L: L is
 * written first, so the wait ends and no ring timeout follows (the review of 2026-11-29). */
void ariel_stop(const char *why)
{
	if (g_l)
		__atomic_store_n(g_l, 1u, __ATOMIC_SEQ_CST);
	printf("[stop] %s", why);
	fflush(stdout);
	_exit(7);
}

/* the system's other libraries, as the submission calls them: no display, no interrupts here (as
 * cq_probe.c) */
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
int sceKernelReserveVirtualRange(void **addr, size_t len, int flags, size_t alignment);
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
struct agc_submit_packet { uint32_t *addr; uint32_t dw_num; uint8_t flags; uint8_t reserved[3]; };
int sceAgcDriverSubmitDcb(const struct agc_submit_packet *packet);
int sceAgcDriverSubmitAcb(uint32_t queue, const struct agc_submit_packet *packet);
void ariel_agc_submit_drain(void);

#define QUEUE    0x20u                  /* the title's first compute queue (AGC_CQ_FIRST), as cq_probe */
#define CMD_DW   4096u
/* sceAgcDcbWriteData's dst: bit 0 engine_sel (0 ME), bits 1-4 dst_sel 5 = memory (agc_cb.c:704-714,
 * PAL PM4_PFP_WRITE_DATA); sceAgcAcbWriteData's dst is dst_sel itself (agc_cb.c:1204-1210) */
#define DCB_DST_MEM  0xau
#define ACB_DST_MEM  5u
#define LABEL_POLICY 0u                 /* cache_policy 0 (LRU), as the gate wait: the labels are UC */
#define WAIT_GE      5u                 /* mesa sid.h:93 WAIT_REG_MEM_GREATER_OR_EQUAL */
#define WAIT_POLL    400u               /* title D's poll interval (research/libSceAgcDriver-spec.md) */
#define SH_USER_DATA_0 ((R_COMPUTE_USER_DATA_0 - 0xB000u) / 4u)   /* 0x240, as test_agc_submit.c hw_acb */

/* direct memory, one 1 MiB mapping */
#define LABEL_LEN  0x10000u             /* the labels' own direct block: S, L, C, E, 64 bytes apart */
#define OFF_GCMD   0x10000u
#define OFF_CCMD   0x20000u
#define DIRECT_LEN 0x100000u
#define SCRATCH    0x10000u             /* blocks A and B, and the reservation at X */

#define S_POLL_NS     500000000ull
#define C_POLL_NS     800000000ull

enum vcase { CASE_NONE, CASE_UNMAP, CASE_MAP, NCASES };
static const char *const k_case[NCASES] = { "none", "unmap", "map" };
enum vmode { MODE_STOCK, MODE_EXPLICIT };
static const char *const k_mode[2] = { "stock", "explicit" };
enum outcome { OUT_FREE, OUT_HELD, OUT_INVALID };
static const char *const k_out[3] = { "FREE", "HELD", "INVALID" };

/* what one case saw */
struct obs {
	bool s_seen;            /* S == 1 within 500 ms of the graphics hand-over */
	bool change_ok;         /* the memory change and the compute hand-over answered 0 */
	bool change_late;       /* the memory change or the hand-over returned only after the release */
	bool e_before;          /* E == 1 before the release: graphics was not held at its wait */
	bool c_before;          /* C == 1 before the release */
	bool c_after;           /* C == 1 once both buffers are done */
	bool e_after;           /* E == 1 once both buffers are done */
};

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

/* ---- the judge (pure; --selftest runs it on synthetic results with its controls) ---- */

/* the outcome of one case; *why says what made it INVALID */
static enum outcome classify(const struct obs *o, const char **why)
{
	*why = "";
	if (!o->s_seen)
		return *why = "graphics did not start (S not seen in 500 ms)", OUT_INVALID;
	if (!o->change_ok)
		return *why = "the memory change or the compute hand-over was refused", OUT_INVALID;
	if (o->change_late)
		return *why = "the memory change or the hand-over returned only after the release (held on the CPU, "
			      "not on the kernel path under test)", OUT_INVALID;
	if (o->e_before)
		return *why = "graphics was not held at its wait (E written before the release)", OUT_INVALID;
	if (!o->c_after)
		return *why = "compute never wrote C", OUT_INVALID;
	if (!o->e_after)
		return *why = "graphics never wrote E", OUT_INVALID;
	return o->c_before ? OUT_FREE : OUT_HELD;
}

/* the pre-registered expectation */
static enum outcome expected(enum vmode m, enum vcase c)
{
	return m == MODE_STOCK && c == CASE_MAP ? OUT_HELD : OUT_FREE;
}

/* true when the case gave its expected outcome */
static bool judge(enum vmode m, enum vcase c, const struct obs *o, enum outcome *got, const char **why)
{
	*got = classify(o, why);
	return *got != OUT_INVALID && *got == expected(m, c);
}

/* the mode file's text (NULL: absent) -> 0 stock, 1 explicit, -1 another value */
static int parse_mode(const char *text)
{
	if (!text)
		return MODE_STOCK;
	char *end;
	errno = 0;
	long v = strtol(text, &end, 10);
	while (*end == '\n' || *end == ' ')
		end++;
	if (errno || end == text || *end)
		return -1;
	return v == 0 ? MODE_STOCK : v == 1 ? MODE_EXPLICIT : -1;
}

/* ---- the buffers ---- */

static uint8_t *g_base;

static void cb_at(struct cb *c, uint32_t *at)
{
	memset(c, 0, sizeof *c);
	c->bottom = c->cursor_up = at;
	c->top = c->cursor_down = at + CMD_DW;
}

static uint32_t cb_dw(const struct cb *c)
{
	return (uint32_t)(c->cursor_up - c->bottom);
}

/* the graphics buffer: S = 1, (state) the SET_SH_REG that ends the opening, the wait L >= 1, E = 1 */
static void build_gfx(struct cb *g, bool state, volatile uint32_t *s, volatile uint32_t *l, volatile uint32_t *e)
{
	static const uint32_t one = 1, zero[2] = { 0, 0 };
	sceAgcDcbWriteData(g, DCB_DST_MEM, LABEL_POLICY, (uint64_t)(uintptr_t)s, &one, 1, 0, 1);
	if (state)
		sceAgcCbSetShRegisterRangeDirect(g, SH_USER_DATA_0, zero, 2);
	sceAgcDcbWaitRegMem(g, 0, WAIT_GE, 0, LABEL_POLICY, l, 1, 0xffffffffu, WAIT_POLL);
	sceAgcDcbWriteData(g, DCB_DST_MEM, LABEL_POLICY, (uint64_t)(uintptr_t)e, &one, 1, 0, 1);
}

static void build_compute(struct cb *c, volatile uint32_t *dst)
{
	static const uint32_t one = 1;
	sceAgcAcbWriteData(c, ACB_DST_MEM, LABEL_POLICY, (uint64_t)(uintptr_t)dst, &one, 1, 0, 1);
}

/* PM4 opcodes as agc_submit.c names them (mesa sid.h: PKT3_SET_SH_REG 0x76, PKT3_WAIT_REG_MEM 0x3C):
 * true when a SET_SH_REG comes before the buffer's WAIT_REG_MEM, the order that keeps the wait on
 * the GPU (agc_submit.c keeps_opening) */
static bool state_before_wait(const uint32_t *p, uint32_t dw)
{
	bool state = false;
	for (uint32_t i = 0; i < dw;) {
		uint32_t op = (p[i] >> 8) & 0xffu, n = ((p[i] >> 16) & 0x3fffu) + 2u;
		if (op == 0x76u)
			state = true;
		if (op == 0x3cu)
			return state;
		i += n;
	}
	return false;
}

static int selftest(void)
{
	/* the graphics buffer's order, with the real writers; control: without the SET_SH_REG the wait
	 * opens the buffer (agc_submit.c would carry it out on the CPU) */
	static uint32_t buf[CMD_DW], lab[64];
	struct cb g;
	cb_at(&g, buf);
	build_gfx(&g, true, &lab[0], &lab[16], &lab[48]);
	check(state_before_wait(buf, cb_dw(&g)), "the graphics buffer: a SET_SH_REG before its WAIT_REG_MEM");
	cb_at(&g, buf);
	build_gfx(&g, false, &lab[0], &lab[16], &lab[48]);
	check(!state_before_wait(buf, cb_dw(&g)), "control: without the SET_SH_REG no state comes before the wait");

	/* the mode file */
	check(parse_mode(NULL) == MODE_STOCK, "mode: the parameter absent is stock");
	check(parse_mode("0\n") == MODE_STOCK, "mode: 0 is stock");
	check(parse_mode("1\n") == MODE_EXPLICIT, "mode: 1 is explicit");
	check(parse_mode("2\n") < 0 && parse_mode("") < 0 && parse_mode("Y\n") < 0, "control: 2, empty or Y is refused");

	/* the judge: every pre-registered outcome passes, the opposite fails */
	const struct obs good = { true, true, false, false, true, true, true };
	struct obs held = good;
	held.c_before = false;
	enum outcome got;
	const char *why;
	for (int m = 0; m < 2; m++)
		for (int c = 0; c < NCASES; c++) {
			bool want_held = m == MODE_STOCK && c == CASE_MAP;
			check(judge(m, c, want_held ? &held : &good, &got, &why), "%s %s: the expected %s passes", k_mode[m],
			      k_case[c], want_held ? "HELD" : "FREE");
			check(!judge(m, c, want_held ? &good : &held, &got, &why), "control: %s %s %s fails", k_mode[m],
			      k_case[c], want_held ? "FREE" : "HELD");
		}
	/* named controls of the brief: stock with `map` FREE fails (the defect not seen); the patch with
	 * `map` HELD fails (the fix not seen); stock `none` HELD fails (compute not seen to run) */
	check(!judge(MODE_STOCK, CASE_MAP, &good, &got, &why) && got == OUT_FREE, "control: stock, map FREE fails");
	check(!judge(MODE_EXPLICIT, CASE_MAP, &held, &got, &why) && got == OUT_HELD, "control: explicit, map HELD fails");
	check(!judge(MODE_STOCK, CASE_NONE, &held, &got, &why), "control: stock, none HELD fails");
	/* a case that could not judge fails in every mode, even where its C pattern would match */
	struct obs bad[6];
	for (int k = 0; k < 6; k++)
		bad[k] = held;
	bad[0].s_seen = false;
	bad[1].change_ok = false;
	bad[2].change_late = true;
	bad[3].e_before = true;
	bad[4].c_after = false;
	bad[5].e_after = false;
	for (int k = 0; k < 6; k++) {
		check(!judge(MODE_STOCK, CASE_MAP, &bad[k], &got, &why) && got == OUT_INVALID,
		      "control: an invalid case (%d) fails, stock map", k);
		struct obs f = bad[k];
		f.c_before = true;
		check(!judge(MODE_EXPLICIT, CASE_NONE, &f, &got, &why) && got == OUT_INVALID,
		      "control: an invalid case (%d) fails, explicit none", k);
	}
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

/* polls *p == 1 until deadline; the time it was seen, or 0 */
static uint64_t poll_one(volatile uint32_t *p, uint64_t deadline)
{
	for (;;) {
		uint64_t t = now_ns();
		if (__atomic_load_n(p, __ATOMIC_ACQUIRE) == 1u)
			return t;
		if (t >= deadline)
			return 0;
		struct timespec ts = { 0, 20000 };
		nanosleep(&ts, NULL);
	}
}

static void *g_x;                       /* VA X, the reservation's start */
static int64_t g_pa, g_pb;              /* blocks A and B */
static int g_at_x;                      /* 0 nothing mapped at X, 1 A, 2 B */

static int reserve_x(void)
{
	void *p = g_x;
	int r = sceKernelReserveVirtualRange(&p, SCRATCH, 0x10, 0);
	if (!r && p != g_x)
		r = -1;
	if (!r)
		g_at_x = 0;
	return r;
}

static int map_x(int which)
{
	void *p = g_x;
	int r = sceKernelMapDirectMemory(&p, SCRATCH, 0x33, 0x10, which == 1 ? g_pa : g_pb, 0);
	if (!r && p != g_x)
		r = -1;
	if (!r)
		g_at_x = which;
	return r;
}

static void submit(struct cb *b, bool compute, int *ret)
{
	struct agc_submit_packet pk = { b->bottom, cb_dw(b), 0, { 0 } };
	*ret = compute ? sceAgcDriverSubmitAcb(QUEUE, &pk) : sceAgcDriverSubmitDcb(&pk);
}

/* the second thread: the case's memory change, then the compute hand-over */
struct change {
	enum vcase c;
	struct cb *compute;
	int r_resv, r_map, r_submit;
	uint64_t t_start, t_changed, t_submitted;
};

static void *change_thread(void *arg)
{
	struct change *k = arg;
	k->r_resv = k->r_map = 0;
	if (k->c != CASE_NONE)
		k->r_resv = reserve_x();
	if (k->c == CASE_MAP && !k->r_resv)
		k->r_map = map_x(2);
	k->t_changed = now_ns();
	submit(k->compute, true, &k->r_submit);
	k->t_submitted = now_ns();
	return NULL;
}

static void zero_labels(void)
{
	*g_s = 0, *g_l = 0, *g_c = 0, *g_e = 0;
	__sync_synchronize();
}

/* the warm-up: one compute buffer, then one graphics buffer of the case's shape released at once
 * (Ariel's queues make their own maps at their first buffer; and the CP's sight of the CPU's write
 * of L on the labels' UC mapping is tried here before the timed part). False: the line says why. */
static bool warm_up(void)
{
	struct cb g, c;
	int rg, rc;
	zero_labels();
	cb_at(&c, (uint32_t *)(void *)(g_base + OFF_CCMD));
	build_compute(&c, g_c);
	submit(&c, true, &rc);
	ariel_agc_submit_drain();
	check(!rc && *g_c == 1u, "warm-up: the compute buffer (SubmitAcb %d, C %u)", rc, *g_c);
	zero_labels();
	cb_at(&g, (uint32_t *)(void *)(g_base + OFF_GCMD));
	build_gfx(&g, true, g_s, g_l, g_e);
	uint64_t t0 = now_ns();
	submit(&g, false, &rg);
	uint64_t ts = rg ? 0 : poll_one(g_s, t0 + S_POLL_NS);
	uint32_t e_before = *g_e;
	__atomic_store_n(g_l, 1u, __ATOMIC_SEQ_CST);
	uint64_t tr = now_ns();
	uint64_t te = poll_one(g_e, tr + S_POLL_NS);
	ariel_agc_submit_drain();
	printf("[probe] warm-up: graphics S seen %s%.3f ms after the hand-over, E before the release %u, E seen %.3f ms "
	       "after the CPU wrote L\n", ts ? "" : "NOT within 500 ms; ", ts ? (ts - t0) / 1e6 : 500.0, e_before,
	       te ? (te - tr) / 1e6 : -1.0);
	check(!rg && ts, "warm-up: graphics started (SubmitDcb %d)", rg);
	check(!e_before, "warm-up: graphics held at its wait before the release");
	check(te != 0, "warm-up: the CP saw the CPU's write of L (E within 500 ms of it)");
	return !g_bad;
}

static void run_case(enum vcase vc, struct obs *o)
{
	memset(o, 0, sizeof *o);
	/* the start: A mapped at X, made with no GPU work in flight */
	if (g_at_x == 2 && reserve_x())
		ariel_stop("vm_unmap_probe: the reservation over X at the case's start was refused\n");
	if (g_at_x != 1 && map_x(1))
		ariel_stop("vm_unmap_probe: the map of A at X at the case's start was refused\n");
	zero_labels();
	struct cb g, c;
	cb_at(&g, (uint32_t *)(void *)(g_base + OFF_GCMD));
	cb_at(&c, (uint32_t *)(void *)(g_base + OFF_CCMD));
	build_gfx(&g, true, g_s, g_l, g_e);
	build_compute(&c, g_c);
	int rg;
	uint64_t t0 = now_ns();
	submit(&g, false, &rg);
	uint64_t ts = rg ? 0 : poll_one(g_s, t0 + S_POLL_NS);
	o->s_seen = ts != 0;
	struct change k = { .c = vc, .compute = &c };
	pthread_t th;
	bool started = false;
	uint64_t tc = 0, tr;
	if (o->s_seen) {
		k.t_start = now_ns();
		started = !pthread_create(&th, NULL, change_thread, &k);
		if (started)
			tc = poll_one(g_c, k.t_start + C_POLL_NS);
	}
	o->c_before = tc != 0;
	o->e_before = *g_e == 1u;
	__atomic_store_n(g_l, 1u, __ATOMIC_SEQ_CST);
	tr = now_ns();
	if (started)
		pthread_join(th, NULL);
	ariel_agc_submit_drain();
	uint64_t td = now_ns();
	o->c_after = *g_c == 1u;
	o->e_after = *g_e == 1u;
	o->change_ok = !rg && started && !k.r_resv && !k.r_map && !k.r_submit;
	o->change_late = started && (k.t_changed > tr || k.t_submitted > tr);
	printf("[probe] case %s: SubmitDcb %d; S %s", k_case[vc], rg, ts ? "seen " : "NOT seen in 500 ms\n");
	if (!ts)
		return;
	printf("%.3f ms after the hand-over\n", (ts - t0) / 1e6);
	printf("[probe] case %s: memory change: %s%s; done %.3f ms after the thread's start (%s the release), compute "
	       "handed over at +%.3f ms (SubmitAcb %d)\n", k_case[vc],
	       vc == CASE_NONE ? "none" : "a fixed reservation over X ", vc == CASE_NONE ? "" :
	       vc == CASE_UNMAP ? (k.r_resv ? "refused" : "(unmap)") :
	       (k.r_resv ? "refused" : k.r_map ? "(unmap), then the fixed map of B at X refused" :
	        "(unmap), then a fixed map of B at X (map)"),
	       (k.t_changed - k.t_start) / 1e6, k.t_changed > tr ? "after" : "before",
	       (k.t_submitted - k.t_start) / 1e6, k.r_submit);
	if (tc)
		printf("[probe] case %s: C written %.3f ms after the thread's start, before the release\n", k_case[vc],
		       (tc - k.t_start) / 1e6);
	else
		printf("[probe] case %s: C not written in %.0f ms; the CPU wrote L at +%.3f ms\n", k_case[vc],
		       C_POLL_NS / 1e6, (tr - k.t_start) / 1e6);
	printf("[probe] case %s: E before the release %u; after both buffers (%.3f ms after the release): C %u, E %u\n",
	       k_case[vc], o->e_before, (td - tr) / 1e6, *g_c, *g_e);
}

/* the labels' own direct block, its GPU mapping made again UC on the same BO, offset and VA (the
 * header; agc_submit_gpu.c:121-134 the gate BO's flags). 0, or 1 with the line saying why */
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
	g_s = (volatile uint32_t *)m;
	g_l = g_s + 16, g_c = g_s + 32, g_e = g_s + 48;
	printf("[probe] labels S, L, C, E at %p (a 64 KiB direct block, its GPU mapping AMDGPU_VM_MTYPE_UC)\n", m);
	return 0;
}

static int read_mode(void)
{
	static const char path[] = "/sys/module/amdgpu/parameters/vm_unmap_explicit_sync";
	FILE *f = fopen(path, "r");
	if (!f) {
		printf("[probe] kernel: %s absent: stock\n", path);
		return MODE_STOCK;
	}
	char text[32] = { 0 };
	size_t n = fread(text, 1, sizeof text - 1, f);
	fclose(f);
	text[n] = 0;
	int m = parse_mode(text);
	if (m < 0)
		printf("[fail] kernel: %s reads \"%s\", neither 0 nor 1\n", path, text);
	else
		printf("[probe] kernel: %s = %d: %s\n", path, m, k_mode[m]);
	return m;
}

int main(int argc, char **argv)
{
	static const struct option lo[] = { { "selftest", no_argument, 0, 's' }, { 0, 0, 0, 0 } };
	int o;
	bool self = false, bad = false;
	while ((o = getopt_long(argc, argv, "", lo, NULL)) != -1) {
		if (o == 's')
			self = true;
		else
			bad = true;
	}
	int vc = -1;
	if (!self && optind == argc - 1)
		for (int k = 0; k < NCASES; k++)
			if (!strcmp(argv[optind], k_case[k]))
				vc = k;
	if (bad || (self ? optind != argc : vc < 0)) {
		printf("usage: %s map|unmap|none | --selftest\n", argv[0]);
		return 1;
	}
	if (self)
		return selftest();
	setvbuf(stdout, NULL, _IOLBF, 0);
	int mode = read_mode();
	if (mode < 0)
		return 1;
	printf("[probe] case %s; expected on a %s kernel: %s\n", k_case[vc], k_mode[mode],
	       k_out[expected(mode, vc)]);

	static struct ariel_device dev;
	if (ariel_device_open(&dev, NULL, true) || ariel_memory_init(&dev))
		return 1;
	g_ariel.dev = &dev;
	int64_t phys = -1;
	void *m = NULL;
	if (sceKernelAllocateMainDirectMemory(DIRECT_LEN, 0, 12, &phys) ||
	    sceKernelMapDirectMemory(&m, DIRECT_LEN, 0x33, 0, phys, 0) ||
	    sceKernelAllocateMainDirectMemory(SCRATCH, 0, 12, &g_pa) ||
	    sceKernelAllocateMainDirectMemory(SCRATCH, 0, 12, &g_pb) ||
	    sceKernelReserveVirtualRange(&g_x, SCRATCH, 0, 0) || !g_x) {
		printf("[fail] no direct memory or no reservation\n");
		return 1;
	}
	g_base = m;
	if (labels_uc(&dev))
		return 1;
	if (map_x(1)) {
		printf("[fail] the map of block A at X (%p) inside the reservation\n", g_x);
		return 1;
	}
	printf("[probe] labels at %p, X %p (%#x bytes, blocks A %#" PRIx64 " and B %#" PRIx64 ")\n", (void *)g_s, g_x,
	       SCRATCH, (uint64_t)g_pa, (uint64_t)g_pb);

	if (!warm_up()) {
		printf("[probe] verdict: FAIL before the case: the warm-up did not hold (above); nothing judged\n");
		return 3;
	}
	struct obs ob;
	run_case(vc, &ob);
	enum outcome got;
	const char *why;
	bool ok = judge(mode, vc, &ob, &got, &why);
	check(ok, "case %s on a %s kernel: %s%s%s, expected %s", k_case[vc], k_mode[mode], k_out[got], *why ? ": " : "",
	      why, k_out[expected(mode, vc)]);
	printf("[probe] case %-5s %-8s kernel: %s (expected %s)%s%s\n", k_case[vc], k_mode[mode], k_out[got],
	       k_out[expected(mode, vc)], *why ? ": " : "", why);
	const char *meaning = vc == CASE_NONE ? (ok ? "the control holds: compute runs while graphics waits"
						     : "the control failed: compute was not seen to run while graphics waits")
			      : vc == CASE_UNMAP ? (ok ? "an unmap alone does not hold compute" : "an unmap alone held compute")
			      : mode == MODE_STOCK ? (ok ? "the defect seen: unmap + map held compute behind graphics"
							  : "the defect not seen")
			      : (ok ? "the fix seen: unmap + map does not hold compute" : "the fix not seen");
	printf("[probe] verdict: %s, %d checks, %d bad: %s. Judged: case `%s` on a %s kernel, one run. Not judged in this "
	       "run: the other cases (each its own run; `none` is the control that compute runs while graphics waits, "
	       "so a `map` result stands only with a `none` FREE on the same image), what the console's unmap waits "
	       "for, the title's own loading\n", ok && !g_bad ? "PASS" : "FAIL", g_checks, g_bad, meaning, k_case[vc],
	       k_mode[mode]);
	return ok && !g_bad ? 0 : 3;
}
