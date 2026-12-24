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
 * What this judges: two shaders, three sizes, the wait / copy order; not the compute queue in
 * general (Mesa's failures came from thousands of CTS cases). The verdict line says so.
 *
 * Exit: 0 every check held and both controls were seen; 1 setup (device, memory, shader); 3 a
 * check failed or a control was not seen; 7 a stop by name (the walk, a cut or a fence not reached
 * in 2 s), printed as [stop].
 */
#include <getopt.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "ariel/compute.h"
#include "ariel/device.h"
#include "ariel/heap.h"
#include "ariel/shader.h"
#include "agc_private.h"
#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

/* the system's other libraries, as the submission calls them: no display, no interrupts here */
int ariel_videoout_is_open(int handle) { return 0; }
bool ariel_agc_workload_stream_registered(uint32_t id) { return false; }   /* no stream registered here */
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
/* no sceAgcInit in the probe (agc.c): the preambles write no internal defaults */
int ariel_agc_init_version(void) { return -1; }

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
struct agc_submit_packet { uint32_t *addr; uint32_t dw_num; uint8_t flags; uint8_t reserved[3]; };
int sceAgcDriverSubmitDcb(const struct agc_submit_packet *packet);
int sceAgcDriverSubmitAcb(uint32_t queue, const struct agc_submit_packet *packet);
void ariel_agc_submit_drain(void);

#include "cq_probe_cb.h"

/* tests/compute/fill.asb and tests/compute/fill_cl.asb, embedded by the Makefile (blob2c.py) */
extern const unsigned char cq_probe_fill[], cq_probe_fill_cl[];
extern const size_t cq_probe_fill_size, cq_probe_fill_cl_size;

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
#define OFF_GCMD   0x010000u            /* the graphics buffer */
#define OFF_CCMD   0x030000u            /* the compute buffer */
#define OFF_R      0x100000u            /* guard, output, guard: the reference */
#define OFF_C      0x600000u            /* the same: the path under test */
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
	if (bad || optind != argc) {
		printf("usage: %s [--selftest]\n", argv[0]);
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
