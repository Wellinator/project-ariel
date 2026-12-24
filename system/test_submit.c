// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board test of sceAgcDriverSubmitDcb on the GPU (libs/agc_submit.c,
 * libs/agc_submit_gpu.c; sdk/PROPOSAL-title-submit.md; tests/plans/system.tests `submit`, gfx-ok, no
 * screen). The path title A's first buffer will take, with a buffer of known effects:
 *
 *   written with Ariel's libSceAgc (libs/agc_cb.c) into direct memory, as a title's:
 *     WRITE_DATA 0x1111 to label A; RELEASE_MEM (end of pipe, to L2 as title A's) 0x2222 to B;
 *     NOPs that put the next run at 4 mod 32 bytes (the IB start no run measured yet);
 *     sceAgcDcbSetFlip(port 1, buffer 0, mode 1, 0x77);
 *     RELEASE_MEM 0x3333 to C with an interrupt, context 0x55.
 *   The tessellation rings are title A's (a 256-byte aligned ring of 0x3fff8 bytes in direct
 *   memory, off-chip (0, 0x1ff)): the preamble writes them.
 * Expected: one submission (preamble, run, mark, run, mark), the kernel takes it, no hang; the flip
 * is carried out once with the packet's arguments, A and B already written when it is; the
 * interrupt is delivered once on queue 0 with context 0x55, C written when it is; the fence
 * signals.
 * Control: a second buffer, the same but its WRITE_DATA turned into a NOP of the same length: at
 * its flip label A2 must still hold its initial value, so the check above sees a write that did
 * not happen before the flip.
 * The rendering wait (sceAgcDcbWaitUntilSafeForRendering, port 1 buffer 2): a third buffer,
 * WRITE_DATA 0x4444 to D, the wait, WRITE_DATA 0x5555 to E; the display buffer is reported busy
 * for 50 ms. Expected: through the hold D is written and E is not (the CP holds at the gate), E
 * written once the gate opens, the fence signals. Control: a fourth buffer with E's write before
 * the wait: E is seen written during the hold, so the check sees a write that the gate did not
 * hold.
 * GPU time per frame (sdk/PROPOSAL-gpu-frame-time.md, the system's stamps): the two flip buffers close
 * two known frames under 1 ms each; buffer 2's gate stamps see the 50 ms hold with the pipe empty
 * (>= 45 ms), its busy time without it under 5 ms; control: its wall span holds the hold (>= 45 ms).
 * Exit 0 = every expectation held and the control was seen.
 */
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "ariel/device.h"
#include "agc_private.h"
#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

int ariel_memory_init(struct ariel_device *d);
int sceKernelAllocateMainDirectMemory(size_t len, size_t alignment, int memory_type, int64_t *out);
int sceKernelMapDirectMemory(void **addr, size_t len, int prot, int flags, int64_t start, size_t alignment);

struct cb {
	uint32_t *bottom, *top, *cursor_up, *cursor_down;
	bool (*callback)(struct cb *cb, uint32_t dwords, void *user_data);
	void *user_data;
	uint32_t reserved_dw;
};
uint32_t *sceAgcCbNop(struct cb *buf, uint32_t n);
uint32_t *sceAgcDcbWriteData(struct cb *buf, uint8_t dst, uint8_t cachePolicy, uint64_t address, const void *data,
			     uint32_t n, uint8_t increment, uint8_t confirm);
uint32_t *sceAgcCbReleaseMem(struct cb *buf, uint8_t action, uint16_t gcr, uint8_t dst, uint8_t cache_policy,
			     const volatile void *address, uint8_t data_sel, uint64_t data, uint16_t gds_offset,
			     uint16_t gds_size, uint8_t interrupt, uint32_t ctx_id);
uint32_t *sceAgcDcbSetFlip(struct cb *buf, uint32_t handle, int32_t index, uint32_t mode, int64_t arg);
uint32_t *sceAgcDcbWaitUntilSafeForRendering(struct cb *buf, uint32_t handle, uint32_t index);
struct agc_submit_packet { uint32_t *addr; uint32_t dw_num; uint8_t flags; uint8_t reserved[3]; };
int sceAgcDriverSubmitDcb(const struct agc_submit_packet *packet);
void ariel_agc_submit_drain(void);

#define INIT 0xdeadbeefu

static int g_bad, g_checks;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}

/* the labels of buffer 0 (the test) and 1 (the control): A, B, C each */
static volatile uint32_t *g_lab[2][3];
static int g_cur;                       /* the buffer being carried out */
static unsigned g_flips[2], g_ints[2];
static uint32_t g_at_flip[2][2], g_at_int[2];
static long long g_flip_args[4];

/* the system's other libraries, as the submission calls them */
int ariel_videoout_is_open(int handle) { return handle == 1; }
bool ariel_agc_workload_stream_registered(uint32_t id) { return false; }   /* no stream registered here */
int sceVideoOutSubmitFlip(int handle, int index, int mode, int64_t arg)
{
	g_flips[g_cur]++;
	g_at_flip[g_cur][0] = g_lab[g_cur][0][0];
	g_at_flip[g_cur][1] = g_lab[g_cur][1][0];
	g_flip_args[0] = handle, g_flip_args[1] = index, g_flip_args[2] = mode, g_flip_args[3] = arg;
	printf("[submit] buffer %d: flip (%d, %d, %d, %#llx): A %#x, B %#x\n", g_cur, handle, index, mode,
	       (unsigned long long)arg, g_at_flip[g_cur][0], g_at_flip[g_cur][1]);
	return 0;
}
/* the worker's flip, with the frame it closed (GPU time per frame, step 2): kept per buffer */
static uint32_t g_flip_gpu[2][3];
int ariel_videoout_submit_flip_gpu(int handle, int index, int mode, int64_t arg, uint32_t gpu_ns, uint32_t extra_ns,
				   uint32_t gpu_flags)
{
	if (g_cur < 2)
		g_flip_gpu[g_cur][0] = gpu_ns, g_flip_gpu[g_cur][1] = extra_ns, g_flip_gpu[g_cur][2] = gpu_flags;
	return sceVideoOutSubmitFlip(handle, index, mode, arg);
}
void ariel_videoout_gpu_source(int (*take)(uint32_t *gpu_ns, uint32_t *extra_ns)) { (void)take; }
void ariel_agc_eop_interrupt(uint32_t queue, uint32_t context)
{
	g_ints[g_cur]++;
	g_at_int[g_cur] = g_lab[g_cur][2][0];
	printf("[submit] buffer %d: interrupt on queue %u, context %#x: C %#x\n", g_cur, queue, context,
	       g_at_int[g_cur]);
	expect("the interrupt's queue", queue, 0);
	expect("the interrupt's context", context, 0x55);
}
/* the end-of-submission event (research/libSceAgcDriver-spec/end-of-submission.md): counted per
 * buffer, after the interrupt (its own path, ariel_agc_eos_event) */
static unsigned g_eos[4], g_ints_at_eos[4];
void ariel_agc_eos_event(uint32_t queue)
{
	if (g_cur >= 0 && g_cur < 4) {
		g_eos[g_cur]++;
		g_ints_at_eos[g_cur] = g_cur < 2 ? g_ints[g_cur] : 0;
	}
	expect("the end-of-submission event's queue", queue, 0);
}
/* the rendering wait's buffers (2: the test, 3: the control): D and E; busy until g_busy_until */
static volatile uint32_t *g_wlab[2][2];
static uint64_t g_busy_until;
static unsigned g_polls[2];
static uint32_t g_at_hold[2][2];
static uint64_t mono(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
int ariel_videoout_slot_at(uint64_t va, int *handle, uint64_t *meta) { return -1; }
int ariel_videoout_buffer_busy(int handle, int index)
{
	if (mono() >= g_busy_until)
		return 0;
	int w = g_cur - 2;
	if (w >= 0 && w < 2) {
		g_polls[w]++;
		g_at_hold[w][0] = g_wlab[w][0][0];
		g_at_hold[w][1] = g_wlab[w][1][0];
	}
	return 1;
}
static uint32_t build_wait(uint32_t *cmd, volatile uint32_t *d, volatile uint32_t *e, bool control)
{
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = cmd;
	c.top = c.cursor_down = cmd + 1024;
	d[0] = INIT;
	e[0] = INIT;
	static const uint32_t vd = 0x4444u, ve = 0x5555u;
	sceAgcDcbWriteData(&c, 10, 0, (uint64_t)(uintptr_t)d, &vd, 1, 0, 1);
	if (control)
		sceAgcDcbWriteData(&c, 10, 0, (uint64_t)(uintptr_t)e, &ve, 1, 0, 1);
	sceAgcDcbWaitUntilSafeForRendering(&c, 1, 2);
	if (!control)
		sceAgcDcbWriteData(&c, 10, 0, (uint64_t)(uintptr_t)e, &ve, 1, 0, 1);
	return (uint32_t)(c.cursor_up - cmd);
}
static uint64_t g_tf;
void ariel_agc_tf_ring(uint64_t *base, uint32_t *size) { *base = g_tf, *size = 0x3fff8u; }
void ariel_agc_hs_offchip(uint32_t out[2]) { out[0] = 0, out[1] = 0x1ff; }
/* no sceAgcInit in this test (agc.c): the preamble writes no internal defaults */
int ariel_agc_init_version(void) { return -1; }

/* writes buffer b at cmd (with its labels in lab); the dwords, and the second run's offset */
static uint32_t build(uint32_t *cmd, volatile uint32_t *lab, bool control, uint32_t *run2)
{
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = cmd;
	c.top = c.cursor_down = cmd + 1024;
	for (int k = 0; k < 3; k++)
		lab[k * 16] = INIT;
	static const uint32_t a = 0x1111u;
	uint32_t *wd = sceAgcDcbWriteData(&c, 10, 0, (uint64_t)(uintptr_t)&lab[0], &a, 1, 0, 1);
	sceAgcCbReleaseMem(&c, 0x28, 0, 1, 0, &lab[16], 1, 0x2222u, 0, 1, 0, 0);
	/* the run after the flip (7 dwords) at 4 mod 32 bytes */
	uint64_t after = (uint64_t)(uintptr_t)(c.cursor_up + 7);
	uint32_t pad = (uint32_t)(((4u - after % 32u) + 32u) % 32u / 4u);
	if (pad == 1)
		pad = 9;        /* a 1-dword NOP is the 0xffff1000 filler; keep to type-3 */
	if (pad)
		sceAgcCbNop(&c, pad);
	sceAgcDcbSetFlip(&c, 1, 0, 1, 0x77);
	*run2 = (uint32_t)(c.cursor_up - cmd);
	sceAgcCbReleaseMem(&c, 0x28, 0, 1, 0, &lab[32], 1, 0x3333u, 0, 1, 2, 0x55);
	if (control)
		wd[0] = (wd[0] & ~0xff00u) | 0x1000u;   /* WRITE_DATA -> NOP, same length */
	return (uint32_t)(c.cursor_up - cmd);
}

int main(void)
{
	static struct ariel_device dev;
	if (ariel_device_open(&dev, NULL, true) || ariel_memory_init(&dev))
		return 1;
	g_ariel.dev = &dev;
	const size_t len = 1u << 20;
	int64_t phys = -1;
	void *m = NULL;
	if (sceKernelAllocateMainDirectMemory(len, 0, 12, &phys) || sceKernelMapDirectMemory(&m, len, 0x33, 0, phys, 0)) {
		printf("[fail] no direct memory\n");
		return 1;
	}
	uint8_t *base = m;
	g_tf = (uint64_t)(uintptr_t)(base + (512u << 10));      /* 256-byte aligned, 0x3fff8 bytes */
	for (int b = 0; b < 2; b++)
		for (int k = 0; k < 3; k++)
			g_lab[b][k] = (volatile uint32_t *)(void *)(base + 0x10000u * (b + 1) + k * 64u);

	for (int b = 0; b < 2; b++) {
		uint32_t *cmd = (uint32_t *)(void *)(base + 0x40000u * (b + 1) + 16u);   /* 16 mod 32, as title A's */
		uint32_t run2 = 0, dw = build(cmd, g_lab[b][0], b == 1, &run2);
		uint64_t run2_va = (uint64_t)(uintptr_t)(cmd + run2);
		printf("[submit] buffer %d%s: %u dwords at %p, the second run at %#" PRIx64 " (%" PRIu64 " mod 32)\n", b,
		       b ? " (control)" : "", dw, (void *)cmd, run2_va, run2_va % 32u);
		expect("the second run at 4 mod 32", (long long)(run2_va % 32u), 4);
		g_cur = b;
		struct agc_submit_packet pk = { cmd, dw, 0, { 0 } };
		expect("SubmitDcb", sceAgcDriverSubmitDcb(&pk), 0);
		ariel_agc_submit_drain();
	}
	/* GPU time per frame (sdk/PROPOSAL-gpu-frame-time.md): each buffer's flip closed a frame from the
	 * system's stamps; a few packets and the preamble, so well under 1 ms of GPU time each */
	{
		struct agc_gpu_frame fr[4];
		unsigned n = ariel_agc_submit_gpu_frames(fr, 4);
		for (unsigned i = 0; i < n; i++)
			printf("[submit] GPU time, frame %u: title %.1f us, extra %.1f us, %s\n", i, fr[i].title_ns / 1e3,
			       fr[i].extra_ns / 1e3, fr[i].known ? "known" : "UNKNOWN");
		expect("GPU time: two frames closed (one flip per buffer)", n, 2);
		expect("GPU time: both known, above 0 and under 1 ms",
		       n == 2 && fr[0].known && fr[1].known && fr[0].title_ns && fr[1].title_ns &&
		       fr[0].title_ns < 1000000u && fr[1].title_ns < 1000000u, 1);
		expect("GPU time: each buffer's flip carries its frame (ARIEL_FR_GPU, the same ns)",
		       n == 2 && g_flip_gpu[0][2] == 1u && g_flip_gpu[1][2] == 1u && g_flip_gpu[0][0] == fr[0].title_ns &&
		       g_flip_gpu[1][0] == fr[1].title_ns, 1);
	}

	for (int w = 0; w < 2; w++) {
		g_wlab[w][0] = (volatile uint32_t *)(void *)(base + 0x30000u + w * 0x1000u);
		g_wlab[w][1] = (volatile uint32_t *)(void *)(base + 0x30000u + w * 0x1000u + 64u);
		uint32_t *cmd = (uint32_t *)(void *)(base + 0xc0000u + w * 0x10000u + 16u);
		uint32_t dw = build_wait(cmd, g_wlab[w][0], g_wlab[w][1], w == 1);
		g_cur = 2 + w;
		g_busy_until = mono() + 50000000ull;
		struct agc_submit_packet pk = { cmd, dw, 0, { 0 } };
		expect("SubmitDcb (rendering wait)", sceAgcDriverSubmitDcb(&pk), 0);
		ariel_agc_submit_drain();
		printf("[submit] buffer %d%s: rendering wait held through %u polls; D %#x, E %#x at the last; after: D %#x, "
		       "E %#x\n", 2 + w, w ? " (control)" : "", g_polls[w], g_at_hold[w][0], g_at_hold[w][1],
		       g_wlab[w][0][0], g_wlab[w][1][0]);
		if (w)
			continue;
		/* GPU time: the gate's stamps see the 50 ms hold with the pipe empty (at least 45 ms: the
		 * hold starts before the submission, which with the preamble takes well under 5 ms); the busy
		 * time without it stays under 5 ms; control: the wall span, start to end, holds the 50 ms */
		const struct agc_gpu_ops *g = ariel_agc_gpu();
		uint64_t s0 = g->stamp(AGC_STAMP_START), gb = g->stamp(AGC_STAMP_GATE_BEFORE(0)),
			 ga = g->stamp(AGC_STAMP_GATE_AFTER(0)), s1 = g->stamp(AGC_STAMP_END);
		bool all = s0 && gb && ga && s1 && s0 <= gb && gb <= ga && ga <= s1;
		uint64_t busy = all ? (gb - s0) + (s1 - ga) : 0, wall = all ? s1 - s0 : 0;
		printf("[submit] GPU time, buffer 2: start %" PRIu64 ", gate drained +%.1f us, passed +%.1f us, end +%.1f us "
		       "(ns of the GPU counter): busy %.1f us, wall %.1f us\n", s0, all ? (gb - s0) / 1e3 : 0.0,
		       all ? (ga - s0) / 1e3 : 0.0, all ? (s1 - s0) / 1e3 : 0.0, busy / 1e3, wall / 1e3);
		expect("GPU time: the four stamps written, in order", all, 1);
		expect("GPU time: the gate's empty pipe at least 45 ms", all && ga - gb >= 45000000u, 1);
		expect("GPU time: the busy time without the gate under 5 ms", all && busy < 5000000u, 1);
		g_checks++;
		if (all && wall >= 45000000u) {
			printf("[submit] control: the wall span holds the hold (%.1f ms): the split sees what it leaves out\n",
			       wall / 1e6);
		} else {
			printf("[bad] control: the wall span %.1f ms\n", wall / 1e6);
			g_bad++;
		}
	}
	expect("the wait polled the display buffer during the hold", g_polls[0] > 10, 1);
	expect("D written before the gate, during the hold", g_at_hold[0][0], 0x4444);
	expect("E not written while the gate is shut", g_at_hold[0][1], INIT);
	expect("E written after the gate opened", g_wlab[0][1][0], 0x5555);
	g_checks++;
	if (g_polls[1] > 10 && g_at_hold[1][1] == 0x5555) {
		printf("[submit] control: E2, written before the wait, is seen during the hold (%#x): the check sees "
		       "a write the gate did not hold\n", g_at_hold[1][1]);
	} else {
		printf("[bad] control: polls %u, E2 during the hold %#x\n", g_polls[1], g_at_hold[1][1]);
		g_bad++;
	}

	expect("one flip", g_flips[0], 1);
	expect("the flip's port", g_flip_args[0], 1);
	expect("the flip's buffer", g_flip_args[1], 0);
	expect("the flip's mode", g_flip_args[2], 1);
	expect("the flip's argument", g_flip_args[3], 0x77);
	expect("A written before the flip", g_at_flip[0][0], 0x1111);
	expect("B written before the flip", g_at_flip[0][1], 0x2222);
	expect("one interrupt", g_ints[0], 1);
	expect("C written before the interrupt", g_at_int[0], 0x3333);
	expect("one end-of-submission event, after the interrupt", g_eos[0] == 1 && g_ints_at_eos[0] == 1, 1);
	expect("A after", g_lab[0][0][0], 0x1111);
	expect("C after", g_lab[0][2][0], 0x3333);
	/* control: the second buffer's WRITE_DATA was a NOP */
	g_checks++;
	if (g_flips[1] == 1 && g_at_flip[1][0] == INIT && g_at_flip[1][1] == 0x2222 && g_lab[1][2][0] == 0x3333) {
		printf("[submit] control: A2 at its flip %#x (never written), B2 %#x: the check sees a missing write\n",
		       g_at_flip[1][0], g_at_flip[1][1]);
	} else {
		printf("[bad] control: flips %u, A2 at the flip %#x, B2 %#x, C2 %#x\n", g_flips[1], g_at_flip[1][0],
		       g_at_flip[1][1], g_lab[1][2][0]);
		g_bad++;
	}
	printf("[submit] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 3 : 0;
}
