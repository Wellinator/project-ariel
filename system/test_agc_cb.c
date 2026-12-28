// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/agc_cb.c against research/libSceAgc-spec.md: the packets
 * the title's command buffers get, and the buffer's cursors and callback. Run by
 * `make -C system check`. Exit 0 = every expectation held and the control failed as it must.
 *
 * The expected words are written here from published field positions (mesa src/amd/common/sid.h and
 * src/amd/packets/cp_pm4_table_data_gfx11.json, linux drivers/gpu/drm/amd/amdgpu/nvd.h), not from the
 * writers' macros: test_own_packets has the packet of each writer, the other functions its rules.
 *
 * A comparison with third parties' measurements of a console is local: those rows are not in this
 * repository. When private/prosper-rows/agc_cb_rows.inc (prosper) or workload_rows.inc (the workload
 * markers' gist) is on the PC it is compiled in and run; when it is not, the test prints that it was not
 * run and counts nothing for it.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "agc_private.h"
#include "process.h"

#if __has_include("../private/prosper-rows/agc_cb_rows.inc")
#define HAVE_PROSPER_ROWS 1
#endif
#if __has_include("../private/prosper-rows/workload_rows.inc")
#define HAVE_WORKLOAD_ROWS 1
#endif

struct ariel_process g_ariel;

static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }

void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	fflush(stdout);
	_exit(7);
}

struct cb {                     /* the title's object (Kyty / AnyPS5 layout) */
	uint32_t *bottom, *top, *cursor_up, *cursor_down;
	bool (*callback)(struct cb *cb, uint32_t dwords, void *user_data);
	void *user_data;
	uint32_t reserved_dw;
};

uint32_t *sceAgcCbReleaseMem(struct cb *buf, uint8_t action, uint16_t gcr, uint8_t dst, uint8_t cache_policy,
			     const volatile void *address, uint8_t data_sel, uint64_t data, uint16_t gds_offset,
			     uint16_t gds_size, uint8_t interrupt, uint32_t ctx_id);
uint32_t *sceAgcDcbAcquireMem(struct cb *buf, uint8_t engine, uint32_t cb_db_op, uint32_t gcr,
			      const volatile void *base, uint64_t size, uint32_t poll_cycles);

static int g_bad, g_checks;
static int expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got == want)
		return 1;
	printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
	g_bad++;
	return 0;
}

static uint32_t g_mem[64];
static void cb_init(struct cb *c, uint32_t *mem, unsigned n)
{
	memset(c, 0, sizeof *c);
	c->bottom = c->cursor_up = mem;
	c->top = c->cursor_down = mem + n;
}

/* the decoder: field positions from nvd.h, written out here */
struct rm {
	unsigned op, count, event, index, gcr, cache, dst, isel, dsel;
	uint64_t addr, data;
	uint32_t ctx;
};
static struct rm decode(const uint32_t *p)
{
	struct rm r;
	r.op = (p[0] >> 8) & 0xff;                      /* PACKET3 opcode */
	r.count = (p[0] >> 16) & 0x3fff;                /* body dwords - 1 */
	r.event = p[1] & 0x3f;                          /* EVENT_TYPE(x) (x) << 0 */
	r.index = (p[1] >> 8) & 0xf;                    /* EVENT_INDEX(x) (x) << 8 */
	r.gcr = (p[1] >> 12) & 0xfff;                   /* GCR_GLM_WB (1 << 12) .. GCR_SEQ (x << 22), 2 bits */
	r.cache = (p[1] >> 25) & 3;                     /* CACHE_POLICY(x) (x) << 25 */
	r.dst = (p[2] >> 16) & 3;                       /* DST_SEL(x) (x) << 16 */
	r.isel = (p[2] >> 24) & 7;                      /* INT_SEL(x) (x) << 24 */
	r.dsel = (p[2] >> 29) & 7;                      /* DATA_SEL(x) (x) << 29 */
	r.addr = p[3] | (uint64_t)p[4] << 32;
	r.data = p[5] | (uint64_t)p[6] << 32;
	r.ctx = p[7];
	return r;
}

uint32_t *sceAgcDcbSetCxRegistersIndirect(struct cb *buf, const volatile void *regs, uint32_t count);
uint32_t *sceAgcDcbSetShRegistersIndirect(struct cb *buf, const volatile void *regs, uint32_t count);
uint32_t *sceAgcDcbSetUcRegistersIndirect(struct cb *buf, const volatile void *regs, uint32_t count);

uint32_t *sceAgcCbSetShRegisterRangeDirect(struct cb *buf, uint32_t offset, const uint32_t *values, uint32_t count);
uint32_t *sceAgcCbDispatch(struct cb *buf, uint32_t x, uint32_t y, uint32_t z, uint32_t modifier);
uint32_t *sceAgcDcbPushMarker(struct cb *buf, const char *str, uint32_t color);
uint32_t *sceAgcDcbPopMarker(struct cb *buf);
uint32_t *sceAgcDcbEventWrite(struct cb *buf, uint8_t eventType, const volatile void *address);
uint32_t *sceAgcDcbSetIndexSize_0600(struct cb *buf, uint8_t indexSize, uint8_t cachePolicy, uint8_t perInstanceObjectId);
uint32_t *sceAgcDcbSetIndexSize(struct cb *buf, uint8_t indexSize, uint8_t cachePolicy);
uint32_t *sceAgcDcbSetNumInstances(struct cb *buf, uint32_t numInstances);
uint32_t *sceAgcDcbDrawIndex(struct cb *buf, uint32_t indexCount, const volatile void *indexAddress, uint64_t modifier);
uint32_t *sceAgcCbNop(struct cb *buf, uint32_t sizeInDwords);
static int nop_stops(uint32_t n)
{
	static uint32_t mem[16];
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = mem;
	c.top = c.cursor_down = mem + 16;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		sceAgcCbNop(&c, n);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
uint32_t *sceAgcDcbWriteData(struct cb *buf, uint8_t dst, uint8_t cachePolicy, uint64_t address, const void *data,
			     uint32_t numDwords, uint8_t increment, uint8_t writeConfirm);
static int write_data_stops(uint8_t dst, uint64_t address, uint32_t n)
{
	static uint32_t mem[16];
	static const uint32_t one = 1;
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = mem;
	c.top = c.cursor_down = mem + 16;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		sceAgcDcbWriteData(&c, dst, 0, address, &one, n, 0, 0);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
uint32_t *sceAgcDcbWaitRegMem(struct cb *buf, uint8_t size, uint8_t compareFunction, uint8_t operation,
			      uint8_t cachePolicy, const volatile void *address, uint64_t reference, uint64_t mask,
			      uint32_t pollCycles);
static int wait_stops(uint8_t size, uint64_t address, uint8_t compare)
{
	static uint32_t mem[32];
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = mem;
	c.top = c.cursor_down = mem + 32;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		sceAgcDcbWaitRegMem(&c, size, compare, 0, 0, (const void *)(uintptr_t)address, 0, 0, 0);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
int sceAgcGetDataPacketPayloadAddress_0090(uint32_t **addr, uint32_t *cmd, int type);
int sceAgcWriteDataPatchSetAddressOrOffset(uint32_t *cmd, uint64_t address);
int sceAgcWaitRegMemPatchAddress(uint32_t *cmd, const volatile void *address);
int sceAgcQueueEndOfPipeActionPatchAddress(uint32_t *cmd, const volatile void *address);
/* 0 payload (type a), 1 WriteData patch, 2 WaitRegMem patch, 3 ReleaseMem patch on pkt; exit 7 = stop */
static int patch_stops(int which, uint32_t *pkt, uint64_t a)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		uint32_t *pl;
		if (which == 0)
			sceAgcGetDataPacketPayloadAddress_0090(&pl, pkt, (int)a);
		else if (which == 1)
			sceAgcWriteDataPatchSetAddressOrOffset(pkt, a);
		else if (which == 2)
			sceAgcWaitRegMemPatchAddress(pkt, (const void *)(uintptr_t)a);
		else
			sceAgcQueueEndOfPipeActionPatchAddress(pkt, (const void *)(uintptr_t)a);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
uint32_t *sceAgcDcbSetFlip(struct cb *buf, uint32_t videoOutHandle, int32_t displayBufferIndex, uint32_t flipMode,
			   int64_t flipArg);
int ariel_videoout_is_open(int handle) { return handle == 1; }  /* the test's one open port */
static int flip_stops(int32_t index, uint32_t mode)
{
	static uint32_t mem[16];
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = mem;
	c.top = c.cursor_down = mem + 16;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		sceAgcDcbSetFlip(&c, 1, index, mode, 0);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
uint32_t *sceAgcDcbResetQueue(struct cb *buf, uint32_t op, uint32_t state);
uint32_t *sceAgcDcbWaitUntilSafeForRendering(struct cb *buf, uint32_t handle, uint32_t index);
uint32_t *sceAgcDcbDrawIndexAuto(struct cb *buf, uint32_t count, uint64_t modifier);
static int render_wait_stops(uint32_t index)
{
	static uint32_t mem[16];
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = mem;
	c.top = c.cursor_down = mem + 16;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		sceAgcDcbWaitUntilSafeForRendering(&c, 1, index);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static int reset_stops(uint32_t op, uint32_t state)
{
	static uint32_t mem[16];
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = mem;
	c.top = c.cursor_down = mem + 16;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		sceAgcDcbResetQueue(&c, op, state);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static int draw_stops(uint64_t mod)
{
	static uint32_t mem[16];
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = mem;
	c.top = c.cursor_down = mem + 16;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		sceAgcDcbDrawIndex(&c, 3, (const void *)(uintptr_t)0x1000, mod);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static int index_size_stops(uint8_t size, uint8_t policy, uint8_t obj)
{
	static uint32_t mem[16];
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = mem;
	c.top = c.cursor_down = mem + 16;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		sceAgcDcbSetIndexSize_0600(&c, size, policy, obj);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static int event_stops_at(uint8_t type, uint64_t address)
{
	static uint32_t mem[16];
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = mem;
	c.top = c.cursor_down = mem + 16;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		sceAgcDcbEventWrite(&c, type, (const void *)(uintptr_t)address);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static int event_stops(uint8_t type)
{
	return event_stops_at(type, 0);
}
static int sh_range_stops(uint32_t count, int with_values)
{
	static uint32_t mem[64], vals[4];
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = mem;
	c.top = c.cursor_down = mem + 64;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		sceAgcCbSetShRegisterRangeDirect(&c, 0x20c, with_values ? vals : NULL, count);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static unsigned g_cb_calls, g_cb_asked;
static uint32_t g_more[32];
static bool grow(struct cb *c, uint32_t dwords, void *user)
{
	g_cb_calls++;
	g_cb_asked = dwords;
	if (user != (void *)0x1234)
		return false;
	c->bottom = c->cursor_up = g_more;
	c->top = c->cursor_down = g_more + 32;
	return true;
}
static bool refuse(struct cb *c, uint32_t dwords, void *user) { return false; }

static int acquire_stops(uint32_t op, uint32_t gcr, uint64_t base, uint64_t size, uint32_t poll)
{
	struct cb c;
	cb_init(&c, g_mem, 64);
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		sceAgcDcbAcquireMem(&c, 0, op, gcr, (const void *)(uintptr_t)base, size, poll);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int stops_with(struct cb *c)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		sceAgcCbReleaseMem(c, 0x28, 0, 1, 0, NULL, 0, 0, 0, 1, 0, 0);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}


/* Batch 1a (research/libSceAgc-spec/batch-1a-batch-3-lots-12a-12b.md, "Batch 1a") */
uint32_t *sceAgcAcbAcquireMem(struct cb *buf, uint32_t gcr, const volatile void *base, uint64_t size, uint32_t poll);
uint32_t *sceAgcAcbDmaData(struct cb *buf, uint8_t dst, uint8_t dcp, uint64_t daddr, uint8_t src, uint8_t scp,
			   uint64_t saddr, uint32_t n, uint8_t wait, uint8_t wc);
uint32_t *sceAgcDcbDmaData(struct cb *buf, uint8_t engine, uint8_t dst, uint8_t dcp, uint64_t daddr, uint8_t src,
			   uint8_t scp, uint64_t saddr, uint32_t n, uint8_t wait, uint8_t wc, uint8_t block);
uint32_t *sceAgcAcbEventWrite(struct cb *buf, uint8_t type, const volatile void *address);
uint32_t *sceAgcAcbWaitRegMem(struct cb *buf, uint8_t size, uint8_t cmp, uint8_t cp, const volatile void *address,
			      uint64_t ref, uint64_t mask, uint32_t poll);
uint32_t *sceAgcAcbWriteData(struct cb *buf, uint8_t dst, uint8_t cp, uint64_t address, const void *data, uint32_t n,
			     uint8_t inc, uint8_t wc);
uint32_t sceAgcCbDispatchGetSize(void);
uint32_t sceAgcCbNopGetSize(uint32_t n);
uint32_t sceAgcCbSetShRegisterRangeDirectGetSize(uint32_t n);
uint32_t *sceAgcCbSetShRegistersDirect(struct cb *buf, const volatile void *regs, uint32_t n);
uint32_t *sceAgcDcbCondExec(struct cb *buf, const volatile uint32_t *address, uint32_t n);
uint32_t *sceAgcDcbContextStateOp_0100(struct cb *buf, uint32_t op);
uint32_t *sceAgcDcbDispatchIndirect(struct cb *buf, uint32_t offset, uint32_t flags);
uint32_t *sceAgcDcbDrawIndexIndirect(struct cb *buf, uint32_t offset, uint64_t mod);
uint32_t *sceAgcDcbDrawIndirect(struct cb *buf, uint32_t offset, uint64_t mod);
uint32_t *sceAgcDcbDrawIndexIndirectMulti(struct cb *buf, uint32_t offset, uint32_t ci, uint32_t max,
					  const volatile void *count, uint32_t stride, uint64_t mod);
uint32_t *sceAgcDcbDrawIndirectMulti(struct cb *buf, uint32_t offset, uint32_t ci, uint32_t max,
				     const volatile void *count, uint32_t stride, uint64_t mod);
uint32_t *sceAgcDcbDrawIndexMultiInstanced(struct cb *buf, uint32_t count, const volatile void *index,
					   const volatile void *objects, uint32_t instances, uint64_t mod);
uint32_t *sceAgcDcbDrawIndexOffset(struct cb *buf, uint32_t offset, uint32_t count, uint64_t mod);
uint32_t *sceAgcDcbJump(struct cb *buf, uint8_t mode, uint8_t cp, const uint32_t *target, uint32_t n);
uint32_t *sceAgcDcbSetBaseIndirectArgs(struct cb *buf, uint32_t type, const volatile void *address);
uint32_t *sceAgcDcbSetIndexBuffer(struct cb *buf, uint64_t address);
uint32_t *sceAgcDcbSetIndexCount(struct cb *buf, uint32_t count);
uint32_t *sceAgcDcbSetIndexIndirectArgs(struct cb *buf, uint64_t address, uint32_t index);
uint32_t *sceAgcDcbSetPredication(struct cb *buf, uint8_t cond, uint8_t op, uint8_t wait, const volatile void *address,
				  uint32_t n);
uint32_t *sceAgcDcbStallCommandBufferParser(struct cb *buf);
int sceAgcDmaDataPatchSetDstAddressOrOffset(uint32_t *cmd, uint64_t address);
int sceAgcSetCxRegIndirectPatchAddRegisters(uint32_t *cmd, uint32_t n);
int sceAgcSetShRegIndirectPatchSetAddress(uint32_t *cmd, const volatile void *regs);
int sceAgcSetUcRegIndirectPatchAddRegisters(uint32_t *cmd, uint32_t n);

#define A(x) ((const volatile void *)(uintptr_t)(x))
#if defined(HAVE_PROSPER_ROWS) || defined(HAVE_WORKLOAD_ROWS)   /* the helpers of the local rows */
static int g_row;
/* mismatches of one packet against the expected words; the control flips word 1 of the first row */
static int row_words(const char *name, const uint32_t *p, const struct cb *c, const uint32_t *want, unsigned n,
		     int flip)
{
	int miss = 0, first = g_row++ == 0;
	if (p != g_mem || c->cursor_up != g_mem + n) {
		if (!flip)
			printf("[bad] %s: not the packet's address, or the cursor did not move %u\n", name, n);
		miss++;
	}
	for (unsigned i = 0; i < n; i++) {
		uint32_t w = want[i] ^ (flip && first && i == 1 ? 1u : 0u);
		if (p[i] != w) {
			if (!flip)
				printf("[bad] %s dword %u: %#x, want %#x\n", name, i, p[i], w);
			miss++;
		}
	}
	return miss;
}
#define ROW(name, call, ...)                                                                           \
	do {                                                                                           \
		static const uint32_t w_[] = { __VA_ARGS__ };                                          \
		cb_init(&c, g_mem, 64);                                                                \
		uint32_t *p_ = call;                                                                   \
		miss += row_words(name, p_, &c, w_, sizeof w_ / sizeof w_[0], flip);                   \
	} while (0)
#endif

/*
 * The rules of the wait, DMA_DATA and COPY_DATA writers (research/clean-room/av-agc/packet-writers.md 3.6-3.8), one
 * field at a time. Every expected word is written out here from the field positions of mesa
 * packets/cp_pm4_table_data_gfx11.json and sid.h, not from the writers' macros. The controls:
 * agc_cb.c built with AGC_PKT_MUTATION 1..17 (test_agc_cb_r<n>; 18 and 19 are test_own_packets'); check-agc-cb names the check of this
 * function that each one must fail. Called first, so that a mutant reaches its check.
 */
uint32_t *sceAgcDcbCopyData(struct cb *buf, uint8_t dst, uint8_t dcp, uint64_t daddr, uint8_t src, uint8_t scp,
			    uint64_t saddr, uint8_t item, uint8_t wc);
uint32_t *sceAgcAcbCopyData(struct cb *buf, uint8_t dst, uint8_t dcp, uint64_t daddr, uint8_t src, uint8_t scp,
			    uint64_t saddr, uint8_t item, uint8_t wc);

/* 7 when the call stops: 0 a Dcb wait (arg: the operation), 1 an Acb wait (the compare function), 2-4 a
 * Dcb DMA (waitForPrevious, writeConfirm, blockEngine), 5 a Dcb DMA (the byte count), 6 an Acb DMA
 * (writeConfirm), 7 a 32-bit wait in a buffer of arg dwords, 8 a wait, a DMA or a copy (arg) with
 * no command buffer, 9 a 64-bit wait in a buffer of arg dwords */
static int rule_stops(int which, uint32_t arg)
{
	static uint32_t mem[32];
	struct cb c;
	cb_init(&c, mem, which == 7 || which == 9 ? arg : 32);
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		uint8_t f = (uint8_t)arg;
		if (which == 0)
			sceAgcDcbWaitRegMem(&c, 0, 3, f, 0, NULL, 0, 0, 0);
		else if (which == 1)
			sceAgcAcbWaitRegMem(&c, 1, f, 0, NULL, 0, 0, 0);
		else if (which <= 4)
			sceAgcDcbDmaData(&c, 0, 0, 0, 0, 0, 0, 0, 4, which == 2 ? f : 0, which == 3 ? f : 0, which == 4 ? f : 0);
		else if (which == 5)
			sceAgcDcbDmaData(&c, 0, 0, 0, 0, 0, 0, 0, arg, 0, 0, 0);
		else if (which == 6)
			sceAgcAcbDmaData(&c, 0, 0, 0, 0, 0, 0, 4, 0, f);
		else if (which == 7)
			sceAgcAcbWaitRegMem(&c, 0, 3, 0, NULL, 0, 0, 0);
		else if (which == 9)
			sceAgcAcbWaitRegMem(&c, 1, 3, 0, NULL, 0, 0, 0);
		else if (arg == 0)
			sceAgcDcbWaitRegMem(NULL, 0, 3, 0, 0, NULL, 0, 0, 0);
		else if (arg == 1)
			sceAgcAcbDmaData(NULL, 0, 0, 0, 0, 0, 0, 4, 0, 0);
		else
			sceAgcDcbCopyData(NULL, 0, 0, 0, 0, 0, 0, 0, 0);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int words_differ(const char *what, const uint32_t *got, const uint32_t *want, unsigned n)
{
	int miss = 0;
	for (unsigned i = 0; i < n; i++)
		if (got[i] != want[i]) {
			printf("[agc_cb] %s: dword %u is %#x, want %#x\n", what, i, got[i], want[i]);
			miss++;
		}
	return miss;
}

static void test_wait_rules(void)
{
	struct cb c;
	uint32_t *p;

	/* size above 1: null, nothing written, no stop even with the other arguments out of range */
	cb_init(&c, g_mem, 64);
	g_mem[0] = 0x5a5a5a5au;
	expect("wait: size 2 is null", sceAgcDcbWaitRegMem(&c, 2, 3, 0, 0, A(0x1000), 1, 1, 40) == NULL, 1);
	expect("wait: size 2 moves no cursor", c.cursor_up == g_mem && g_mem[0] == 0x5a5a5a5au, 1);
	expect("wait: size 255 is null", sceAgcDcbWaitRegMem(&c, 255, 7, 8, 7, A(0x1003), 0, 0, ~0u) == NULL, 1);
	expect("wait: size 2 is null on the compute queue", sceAgcAcbWaitRegMem(&c, 2, 7, 7, A(0x1003), 0, 0, 0) == NULL, 1);
	expect("wait: the null answers wrote nothing", c.cursor_up == g_mem && g_mem[0] == 0x5a5a5a5au, 1);

	/* the operation: bit 0 -> ENGINE_SEL bit 8, bits 1-2 -> OPERATION bits 6-7, both sizes */
	static const struct { uint8_t op; uint32_t dw1; } o[] = {
		{ 0, 0x013u }, { 1, 0x113u }, { 2, 0x053u }, { 3, 0x153u }, { 4, 0x093u }, { 7, 0x1d3u },
	};
	for (unsigned i = 0; i < 2 * sizeof o / sizeof o[0]; i++) {
		char what[80];
		snprintf(what, sizeof what, "wait: operation %u, size %u", o[i / 2].op, i & 1);
		cb_init(&c, g_mem, 64);
		p = sceAgcDcbWaitRegMem(&c, i & 1, 3, o[i / 2].op, 0, NULL, 0, 0, 0);
		expect(what, p[5], o[i / 2].dw1);
	}
	expect("wait: operation 8 stops", rule_stops(0, 8), 7);
	expect("wait: operation 7 does not stop", rule_stops(0, 7), 0);
	expect("wait: compare function 7 stops on the compute queue", rule_stops(1, 7), 7);
	expect("wait: compare function 6 does not stop", rule_stops(1, 6), 0);
	cb_init(&c, g_mem, 64);
	expect("wait: cache policy 7 is kept to 2 bits", sceAgcDcbWaitRegMem(&c, 0, 0, 0, 7, NULL, 0, 0, 0)[5], 0x06000010u);

	/* an address with every low bit set: the tag as given (bits 32-47 beside its mark), the poll
	 * address aligned to the wait's width with its high half whole */
	static const uint32_t w32[14] = { 0xc0027904u, 0x342u, 0xc8012345u, 0x6789abcfu, 0xc0053c00u, 0x15u, 0x6789abccu,
					  0x00012345u, 0x11u, 0x33u, 10, 0xc0017904u, 0x342u, 0xc8000000u };
	static const uint32_t w64[16] = { 0xc0027900u, 0x342u, 0xc8022345u, 0x6789abcfu, 0xc0079300u, 0x02000015u,
					  0x6789abc8u, 0x00012345u, 0x11u, 0x22u, 0x33u, 0x44u, 10, 0xc0017900u, 0x342u,
					  0xc8000000u };
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbWaitRegMem(&c, 0, 5, 0, 0, A(0x000123456789abcfull), 0x2200000011ull, 0x4400000033ull, 400);
	expect("wait: the 32-bit tag", p[2], w32[2]);
	expect("wait: the 32-bit tag keeps the address as given", p[3], w32[3]);
	expect("wait: the 32-bit poll address has its low bits cleared", p[6], w32[6]);
	expect("wait: the 32-bit frame", words_differ("wait 32", p, w32, 14), 0);
	expect("wait: the 32-bit frame is 14 dwords", c.cursor_up - g_mem, 14);
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbWaitRegMem(&c, 1, 5, 1, A(0x000123456789abcfull), 0x2200000011ull, 0x4400000033ull, 400);
	expect("wait: the 64-bit tag keeps the address as given", p[3], w64[3]);
	expect("wait: the 64-bit poll address has its low bits cleared", p[6], w64[6]);
	expect("wait: the compute closing tag has no RESET_FILTER_CAM", p[13], w64[13]);
	expect("wait: the 64-bit compute frame", words_differ("wait 64", p, w64, 16), 0);

	/* the poll interval: pollCycles / 40 held at 0xffff */
	static const struct { uint32_t cycles, interval; } t[] = {
		{ 39, 0 }, { 40, 1 }, { 400, 10 }, { 40u * 0xffffu, 0xffff }, { 40u * 0x10000u, 0xffff }, { ~0u, 0xffff },
	};
	for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) {
		char what[80];
		snprintf(what, sizeof what, "wait: poll %s, %u cycles", t[i].cycles > 40u * 0xffffu ? "held at 0xffff" : "in units of 40",
			 t[i].cycles);
		cb_init(&c, g_mem, 64);
		expect(what, sceAgcDcbWaitRegMem(&c, 0, 3, 0, 0, NULL, 0, 0, t[i].cycles)[10], t[i].interval);
	}

	/* the room asked for is the frame */
	expect("wait: 14 dwords hold a 32-bit wait", rule_stops(7, 14), 0);
	expect("wait: 13 dwords do not", rule_stops(7, 13), 7);
	expect("wait: 16 dwords hold a 64-bit wait", rule_stops(9, 16), 0);
	expect("wait: 15 dwords do not", rule_stops(9, 15), 7);
	expect("wait: no command buffer stops", rule_stops(8, 0), 7);
}

static void test_copy_rules(void)
{
	struct cb c;
	char what[96];

	/* DMA_DATA, one argument at a time: the control word (dw1) and the command word (dw6) */
	static const struct {
		const char *what;
		uint8_t engine, dst, dcp, src, scp, wait, wc, block;
		uint32_t bytes, control, command;
	} d[] = {
		{ "nothing set", 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
		{ "engine 3 is ENGINE_SEL 1", 3, 0, 0, 0, 0, 0, 0, 0, 0, 1u, 0 },
		{ "dst bits 0-1 are DST_SEL", 0, 3, 0, 0, 0, 0, 0, 0, 0, 0x00300000u, 0 },
		{ "dst bit 2 is DAS", 0, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0x08000000u },
		{ "dst bit 3 is DAIC", 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0x20000000u },
		{ "dst bits 4-7 are dropped", 0, 0xf0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
		{ "src bits 0-1 are SRC_SEL", 0, 0, 0, 3, 0, 0, 0, 0, 0, 0x60000000u, 0 },
		{ "src bit 2 is SAS", 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0x04000000u },
		{ "src bit 3 is SAIC", 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0x10000000u },
		{ "the destination policy, 2 bits", 0, 0, 7, 0, 0, 0, 0, 0, 0, 0x06000000u, 0 },
		{ "the source policy, 2 bits", 0, 0, 0, 0, 7, 0, 0, 0, 0, 0x00006000u, 0 },
		{ "waitForPrevious is RAW_WAIT", 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0x40000000u },
		{ "writeConfirm is bit 31", 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0x80000000u },
		{ "blockEngine is CP_SYNC", 0, 0, 0, 0, 0, 0, 0, 1, 0, 0x80000000u, 0 },
		{ "26 bits of bytes", 0, 0, 0, 0, 0, 0, 0, 0, 0x03ffffffu, 0, 0x03ffffffu },
	};
	for (unsigned i = 0; i < sizeof d / sizeof d[0]; i++) {
		const uint32_t want[7] = { 0xc0055000u, d[i].control, 0x55667788u, 0x11223344u, 0xddeeff01u, 0x99aabbccu,
					   d[i].command };
		snprintf(what, sizeof what, "dma: %s", d[i].what);
		cb_init(&c, g_mem, 64);
		uint32_t *p = sceAgcDcbDmaData(&c, d[i].engine, d[i].dst, d[i].dcp, 0x99aabbccddeeff01ull, d[i].src, d[i].scp,
					       0x1122334455667788ull, d[i].bytes, d[i].wait, d[i].wc, d[i].block);
		expect(what, words_differ(what, p, want, 7), 0);
		if (d[i].engine || d[i].block)
			continue;
		snprintf(what, sizeof what, "dma: %s (compute)", d[i].what);
		cb_init(&c, g_mem, 64);
		p = sceAgcAcbDmaData(&c, d[i].dst, d[i].dcp, 0x99aabbccddeeff01ull, d[i].src, d[i].scp, 0x1122334455667788ull,
				     d[i].bytes, d[i].wait, d[i].wc);
		expect(what, words_differ(what, p, want, 7), 0);
	}
	for (int f = 2; f <= 4; f++) {
		snprintf(what, sizeof what, "dma: flag %d of 2 stops", f - 2);
		expect(what, rule_stops(f, 2), 7);
		snprintf(what, sizeof what, "dma: flag %d of 1 does not stop", f - 2);
		expect(what, rule_stops(f, 1), 0);
	}
	expect("dma: a compute writeConfirm of 2 stops", rule_stops(6, 2), 7);
	expect("dma: a byte count past 26 bits stops", rule_stops(5, 0x04000000u), 7);
	expect("dma: no command buffer stops", rule_stops(8, 1), 7);

	/* COPY_DATA: the control word of each queue's form */
	static const struct {
		const char *what;
		int compute;
		uint8_t dst, dcp, src, scp, item, wc;
		uint32_t control;
	} k[] = {
		{ "graphics src starts at bit 1", 0, 0, 0, 0x1e, 0, 0, 0, 0x0000000fu },
		{ "graphics src bit 0 is the engine", 0, 0, 0, 1, 0, 0, 0, 0x40000000u },
		{ "graphics dst starts at bit 1, bit 0 dropped", 0, 0x0b, 0, 0, 0, 0, 0, 0x00000500u },
		{ "compute src as given, no engine", 1, 0, 0, 0x1f, 0, 0, 0, 0x0000000fu },
		{ "compute dst as given", 1, 0x0b, 0, 0, 0, 0, 0, 0x00000b00u },
		{ "graphics policies, 2 bits each", 0, 0, 7, 0, 5, 0, 0, 0x06002000u },
		{ "compute policies, 2 bits each", 1, 0, 5, 0, 7, 0, 0, 0x02006000u },
		{ "the item size is COUNT_SEL", 0, 0, 0, 0, 0, 1, 0, 0x00010000u },
		{ "the write confirm is WR_CONFIRM", 1, 0, 0, 0, 0, 0, 1, 0x00100000u },
	};
	for (unsigned i = 0; i < sizeof k / sizeof k[0]; i++) {
		const uint32_t want[6] = { 0xc0044000u, k[i].control, 0x55667788u, 0x11223344u, 0xddeeff01u, 0x99aabbccu };
		cb_init(&c, g_mem, 64);
		uint32_t *p = (k[i].compute ? sceAgcAcbCopyData : sceAgcDcbCopyData)(
			&c, k[i].dst, k[i].dcp, 0x99aabbccddeeff01ull, k[i].src, k[i].scp, 0x1122334455667788ull, k[i].item, k[i].wc);
		snprintf(what, sizeof what, "copy: %s", k[i].what);
		expect(what, words_differ(what, p, want, 6), 0);
	}
	expect("copy: no command buffer stops", rule_stops(8, 2), 7);
}

static int base_args_stops(uint32_t type)
{
	static uint32_t mem[16];
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = mem;
	c.top = c.cursor_down = mem + 16;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		sceAgcDcbSetBaseIndirectArgs(&c, type, NULL);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* the library's context-state memory as sceAgcInit(13) would leave it (agc_private.h struct
 * agc_ctx_mem); made-up addresses with a distinct high half. The count is made up too (version 13's
 * list has 487 pairs): only its place in the packet is tested */
#define CTX_LABEL 0x7ff00010000ull
#define CTX_LIST  0x7ff00020000ull
static void ctx_fake(bool ready, bool list)
{
	ariel_agc_ctx.version = list ? 13u : 10u;
	ariel_agc_ctx.label_va = CTX_LABEL;
	ariel_agc_ctx.list_va = list ? CTX_LIST : 0;
	ariel_agc_ctx.count = list ? 490u : 0;
	ariel_agc_ctx.ready = ready;
}

/* the exit status of operation `op` in a child: 7 a stop, 0 none */
static int context_op_stops(uint32_t op, bool ready, bool list)
{
	static uint32_t mem[64];
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = mem;
	c.top = c.cursor_down = mem + 64;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		ctx_fake(ready, list);
		sceAgcDcbContextStateOp_0100(&c, op);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static int patch_add_stops(uint32_t *cmd, uint32_t n)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		sceAgcSetCxRegIndirectPatchAddRegisters(cmd, n);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/*
 * sceAgcDcbContextStateOp_0100 (sdk/PROPOSAL-context-state.md C-A). The expected words are written
 * from research/libSceAgc-spec/context-state-op-and-board.md, "sceAgcDcbContextStateOp_0100, the
 * four operations" (the table, S, R) and tests/core/ctxstate_probe.c (s_block, the words that ran
 * on the board), with CONTEXT_CONTROL's 3 dwords as a NOP of 3 (decision G1), not from agc_cb.c.
 * Label 0x7ff_00010000, list 0x7ff_00020000, a made-up count of 490 pairs (ctx_fake).
 */
#define S_WORDS(op, half, srclo, srchi)                                                                \
	0xc0032200u, 0x00010000u + (half), 0x7ffu, 0, 8,                     /* COND_EXEC, 8 dwords */ \
	0xc0064900u, 0x06000528u, 0x04010000u, 0, 0, 0, 0, 0x08100000u + (op), /* RELEASE_MEM INT_SEL 4 */ \
	0xc0071e00u, 0x40000267u, 0x00010000u, 0x7ffu, (srclo), (srchi), 0, 0, 6   /* ATOMIC_MEM */
#define CC_NOP   0xc0011000u, 0, 0                                      /* CONTEXT_CONTROL's place */
#define R_WORDS  0xc0039f00u, 0x00020000u, 0x7ffu, 0x80000000u, 490u    /* LOAD_CONTEXT_REG_INDEX */
uint64_t sceAgcDcbContextStateOpGetSize(uint32_t operation);
static const uint32_t k_op0[] = { R_WORDS };
static const uint32_t k_op1[] = { S_WORDS(1, 0, 1, 0), CC_NOP, 0xc0001200u, 1 };
static const uint32_t k_op2[] = { CC_NOP, S_WORDS(2, 4, 0, 1), 0xc0001200u, 2 };
static const uint32_t k_op3[] = { S_WORDS(3, 0, 1, 0), CC_NOP, 0xc0001200u, 1, R_WORDS };

/* mismatches of operations 0-3 against the words above, and of the bytes against GetSize; flip:
 * one word of operation 3 changed (the control) */
static int check_ctx_ops(int flip)
{
	static const uint32_t *const want[4] = { k_op0, k_op1, k_op2, k_op3 };
	static const unsigned n[4] = { 5, 27, 27, 32 };
	int miss = 0;
	struct cb c;
	ctx_fake(true, true);
	for (uint32_t op = 0; op < 4; op++) {
		memset(g_mem, 0xa5, sizeof g_mem);
		cb_init(&c, g_mem, 64);
		uint32_t *p = sceAgcDcbContextStateOp_0100(&c, op);
		uint64_t bytes = (uint64_t)(c.cursor_up - g_mem) * 4u;
		if (p != g_mem || bytes != sceAgcDcbContextStateOpGetSize(op) || bytes != n[op] * 4u) {
			if (!flip)
				printf("[bad] ContextStateOp_0100(%u): answer %p, %llu bytes, GetSize %llu\n", op, (void *)p,
				       (unsigned long long)bytes, (unsigned long long)sceAgcDcbContextStateOpGetSize(op));
			miss++;
		}
		for (unsigned i = 0; i < n[op]; i++) {
			uint32_t w = want[op][i] ^ (flip && op == 3u && i == 15u ? 0x40u : 0u);
			if (g_mem[i] != w) {
				if (!flip)
					printf("[bad] ContextStateOp_0100(%u) dword %u: %#x, want %#x\n", op, i, g_mem[i], w);
				miss++;
			}
		}
	}
	return miss;
}

static void test_ctx_ops(void)
{
	struct cb c;
	_Static_assert(sizeof k_op0 == 20 && sizeof k_op1 == 108 && sizeof k_op2 == 108 && sizeof k_op3 == 128,
		       "the expected words hold the console's sizes");
	expect("ContextStateOp_0100: operations 0-3 are the console's words (CONTEXT_CONTROL a same-size NOP), "
	       "bytes == GetSize", check_ctx_ops(0), 0);
	int ctl = check_ctx_ops(1);
	g_checks++;
	if (ctl != 1) {
		printf("[bad] control: a changed context-state word (operation 3's label address) gave %d mismatches, "
		       "want 1\n", ctl);
		g_bad++;
	} else
		printf("[agc_cb] control: a changed context-state word is seen (1 mismatch)\n");

	/* past 3: CLEAR_STATE (op & 0xf), the answer null */
	cb_init(&c, g_mem, 64);
	expect("ContextStateOp_0100(5): answers null", sceAgcDcbContextStateOp_0100(&c, 5) == NULL, 1);
	expect("ContextStateOp_0100(5): CLEAR_STATE 5, 2 dwords",
	       g_mem[0] == 0xc0001200u && g_mem[1] == 5u && c.cursor_up == g_mem + 2, 1);
	cb_init(&c, g_mem, 64);
	sceAgcDcbContextStateOp_0100(&c, 0x5a6b7c9eu);
	expect("ContextStateOp_0100(0x5a6b7c9e): CLEAR_STATE 14, the low 4 bits", g_mem[1], 14);

	/* the stops, each with its control */
	expect("ContextStateOp_0100: operation 3 with no sceAgcInit stops", context_op_stops(3, false, false), 7);
	expect("ContextStateOp_0100: operation 1 with no sceAgcInit stops (the label)", context_op_stops(1, false, false), 7);
	expect("ContextStateOp_0100 control: operation 3 after sceAgcInit(13) does not stop",
	       context_op_stops(3, true, true), 0);
	expect("ContextStateOp_0100: operation 0 with no list (version 10) stops", context_op_stops(0, true, false), 7);
	expect("ContextStateOp_0100: operation 3 with no list (version 10) stops", context_op_stops(3, true, false), 7);
	expect("ContextStateOp_0100 control: operation 2 with no list does not stop", context_op_stops(2, true, false), 0);
	expect("ContextStateOp_0100 control: operation 9 with no sceAgcInit does not stop (CLEAR_STATE only)",
	       context_op_stops(9, false, false), 0);
}

static void test_batch1a(void)
{
	struct cb c;
	uint32_t *p;
	expect("SetBaseIndirectArgs: type 2 stops (SHADER_TYPE is one header bit)", base_args_stops(2), 7);
	expect("SetBaseIndirectArgs control: type 1 does not stop", base_args_stops(1), 0);
	/* CbSetShRegistersDirect: 12 bytes a register (one SET_SH_REG each) */
	static const uint32_t pairs[4] = { 0x10c, 0xaaaa, 0x1000a, 0xbbbb };
	cb_init(&c, g_mem, 64);
	p = sceAgcCbSetShRegistersDirect(&c, pairs, 2);
	expect("ShRegistersDirect: 2 registers, 24 bytes", (c.cursor_up - g_mem) * 4, 24);
	expect("ShRegistersDirect: one SET_SH_REG each, offsets to 16 bits",
	       p[0] == 0xc0017600u && p[1] == 0x10cu && p[2] == 0xaaaau && p[3] == 0xc0017600u && p[4] == 0xau &&
		       p[5] == 0xbbbbu, 1);
	expect("ShRegistersDirect: 0 registers write nothing", sceAgcCbSetShRegistersDirect(&c, NULL, 0) == c.cursor_up, 1);

	/* AcbWriteData: dst 5 at DST_SEL with no engine bit (AnyPS5 Command/src/Memory.cpp:67) */
	static const uint32_t one = 0x1234u;
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbWriteData(&c, 5, 3, 0x1000, &one, 1, 1, 1);
	expect("AcbWriteData: WRITE_DATA of 5 dwords", p[0], 0xc0033700u);
	expect("AcbWriteData: dst_sel 5, no increment, confirm, policy 3", p[1], 0x06110500u);
	expect("AcbWriteData: address and data", p[2] == 0x1000 && p[3] == 0 && p[4] == 0x1234u, 1);

	/* the patches */
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbDmaData(&c, 0, 0, 0, 0, 0, 0, 4, 0, 0);
	expect("DmaData patch: answers 0", sceAgcDmaDataPatchSetDstAddressOrOffset(p, 0x1122334455667788ull), 0);
	expect("DmaData patch: dw4-5 the destination", p[4] == 0x55667788u && p[5] == 0x11223344u && p[2] == 0, 1);
	uint32_t ld[5] = { 0xc0039f00u, 0, 0, 0x80000000u, 2 };
	expect("Cx patch add: answers 0", sceAgcSetCxRegIndirectPatchAddRegisters(ld, 3), 0);
	expect("Cx patch add: the count 2 + 3", ld[4], 5);
	expect("Cx patch add: past 14 bits stops", patch_add_stops(ld, 0x3ffbu), 7);
	expect("Cx patch add control: up to 14 bits does not stop", patch_add_stops(ld, 0x3ffau), 0);
	ld[0] = 0xc0036300u;
	expect("Cx patch add: an SH packet stops", patch_add_stops(ld, 1), 7);
	expect("Sh patch address: answers 0", sceAgcSetShRegIndirectPatchSetAddress(ld, A(0x123456789abcdefull)), 0);
	expect("Sh patch address: low two bits cleared", ld[1] == 0x89abcdecu && ld[2] == 0x01234567u, 1);
	ld[0] = 0xc0036400u;
	expect("Uc patch add: answers 0", sceAgcSetUcRegIndirectPatchAddRegisters(ld, 1), 0);
	/* a compute-queue wait is patched as the graphics one is */
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbWaitRegMem(&c, 0, 3, 0, NULL, 1, 0xffffffffu, 0);
	expect("Acb wait patch: answers 0", sceAgcWaitRegMemPatchAddress(p, A(0x2000)), 0);
	expect("Acb wait patch: tag and wait address", p[3] == 0x2000u && p[6] == 0x2000u, 1);
}
/*
 * Lot 12a (research/libSceAgc-spec/batch-1a-batch-3-lots-12a-12b.md, "Lot 12a"), the GetSize functions:
 * every sibling writer Ariel has must move the cursor by exactly the size answered (its packet's own
 * length: test_own_packets); a size with no such writer: test_packet_lengths.
 */
uint32_t sceAgcAcbAcquireMemGetSize(void), sceAgcAcbAtomicGdsGetSize(void), sceAgcAcbAtomicMemGetSize(void),
	sceAgcAcbCondExecGetSize(void), sceAgcAcbCopyDataGetSize(void), sceAgcAcbDispatchIndirectGetSize(void),
	sceAgcAcbDmaDataGetSize(void), sceAgcAcbJumpGetSize(void), sceAgcAcbPrimeUtcl2GetSize(void),
	sceAgcAcbQueueEndOfShaderActionGetSize(void), sceAgcAcbRewindGetSize(void), sceAgcCbBranchGetSize(void),
	sceAgcCbCondWriteGetSize(void), sceAgcCbQueueEndOfPipeActionGetSize(void), sceAgcDcbAcquireMemGetSize(void),
	sceAgcDcbCopyDataGetSize(void), sceAgcDcbDispatchIndirectGetSize(void), sceAgcDcbDmaDataGetSize(void),
	sceAgcDcbDrawIndexAutoGetSize(void), sceAgcDcbDrawIndirectGetSize(void), sceAgcDcbJumpGetSize(void),
	sceAgcDcbRewindGetSize(void), sceAgcDcbSetBaseDrawIndirectArgsGetSize(void),
	sceAgcDcbSetCxRegisterDirectGetSize(void), sceAgcDcbSetNumInstancesGetSize(void),
	sceAgcDcbSetPredicationDisableGetSize(void), sceAgcDcbSetShRegisterDirectGetSize(void),
	sceAgcDcbSetUcRegisterDirectGetSize(void), sceAgcDcbStallCommandBufferParserGetSize(void);
uint32_t sceAgcDcbSetCxRegistersIndirectGetSize(uint32_t), sceAgcDcbSetShRegistersIndirectGetSize(uint32_t),
	sceAgcDcbSetUcRegistersIndirectGetSize(uint32_t), sceAgcCbSetUcRegisterRangeDirectGetSize(uint32_t),
	sceAgcCbSetShRegistersDirectGetSize(uint32_t), sceAgcCbSetUcRegistersDirectGetSize(uint32_t),
	sceAgcDcbWriteDataGetSize(uint32_t), sceAgcAcbWaitOnAddressGetSize(uint32_t),
	sceAgcDcbWaitOnAddressGetSize(uint32_t);
uint32_t sceAgcAcbEventWriteGetSize(uint8_t), sceAgcDcbEventWriteGetSize(uint8_t);

/* the sibling writers: cursor bytes moved by one call with valid arguments */
#define MOVED(call) (cb_init(&c, g_mem, 64), (void)(call), (long long)(c.cursor_up - g_mem) * 4)
static void check_sibling_sizes(void)
{
	struct cb c;
	static uint32_t pairs[8] __attribute__((aligned(8))) = { 0x191, 0, 0x192, 0x401, 0x10000002u, 2, 0x3ff, 7 };
	static const uint32_t data[4] = { 1, 2, 3, 4 };
	expect("sibling: AcbAcquireMem writes AcbAcquireMemGetSize",
	       MOVED(sceAgcAcbAcquireMem(&c, 0, NULL, 0, 0)), sceAgcAcbAcquireMemGetSize());
	expect("sibling: DcbAcquireMem writes DcbAcquireMemGetSize",
	       MOVED(sceAgcDcbAcquireMem(&c, 0, 0, 0, NULL, 0, 0)), sceAgcDcbAcquireMemGetSize());
	expect("sibling: AcbDmaData writes AcbDmaDataGetSize",
	       MOVED(sceAgcAcbDmaData(&c, 0, 0, 0x1000, 0, 0, 0x2000, 4, 0, 0)), sceAgcAcbDmaDataGetSize());
	expect("sibling: DcbDmaData writes DcbDmaDataGetSize",
	       MOVED(sceAgcDcbDmaData(&c, 0, 0, 0, 0x1000, 0, 0, 0x2000, 4, 0, 0, 0)), sceAgcDcbDmaDataGetSize());
	expect("sibling: AcbEventWrite writes AcbEventWriteGetSize",
	       MOVED(sceAgcAcbEventWrite(&c, 0x11, NULL)), sceAgcAcbEventWriteGetSize(0x11));
	expect("sibling: DcbEventWrite writes DcbEventWriteGetSize (type 0x11 and CS_PARTIAL_FLUSH)",
	       MOVED(sceAgcDcbEventWrite(&c, 0x11, NULL)) == sceAgcDcbEventWriteGetSize(0x11) &&
		       MOVED(sceAgcDcbEventWrite(&c, 0x07, NULL)) == sceAgcDcbEventWriteGetSize(0x07),
	       1);
	expect("sibling: DcbEventWrite of PIXEL_PIPE_STAT_DUMP writes its GetSize, 16",
	       MOVED(sceAgcDcbEventWrite(&c, 0x39, data)) == 16 && sceAgcDcbEventWriteGetSize(0x39) == 16, 1);
	expect("sibling: DcbDispatchIndirect writes DcbDispatchIndirectGetSize",
	       MOVED(sceAgcDcbDispatchIndirect(&c, 0, 0)), sceAgcDcbDispatchIndirectGetSize());
	expect("sibling: DcbDrawIndirect writes DcbDrawIndirectGetSize",
	       MOVED(sceAgcDcbDrawIndirect(&c, 0, 0)), sceAgcDcbDrawIndirectGetSize());
	expect("sibling: DcbDrawIndexAuto writes DcbDrawIndexAutoGetSize",
	       MOVED(sceAgcDcbDrawIndexAuto(&c, 3, 0)), sceAgcDcbDrawIndexAutoGetSize());
	expect("sibling: DcbJump writes DcbJumpGetSize",
	       MOVED(sceAgcDcbJump(&c, 0, 0, data, 4)), sceAgcDcbJumpGetSize());
	expect("sibling: DcbSetNumInstances writes DcbSetNumInstancesGetSize",
	       MOVED(sceAgcDcbSetNumInstances(&c, 1)), sceAgcDcbSetNumInstancesGetSize());
	expect("sibling: DcbStallCommandBufferParser writes its GetSize",
	       MOVED(sceAgcDcbStallCommandBufferParser(&c)), sceAgcDcbStallCommandBufferParserGetSize());
	expect("sibling: DcbSetBaseIndirectArgs (draw, type 0) writes DcbSetBaseDrawIndirectArgsGetSize",
	       MOVED(sceAgcDcbSetBaseIndirectArgs(&c, 0, pairs)), sceAgcDcbSetBaseDrawIndirectArgsGetSize());
	expect("sibling: DcbSet{Cx,Sh,Uc}RegistersIndirect write their GetSize (4 registers)",
	       MOVED(sceAgcDcbSetCxRegistersIndirect(&c, pairs, 4)) == sceAgcDcbSetCxRegistersIndirectGetSize(4) &&
		       MOVED(sceAgcDcbSetShRegistersIndirect(&c, pairs, 4)) ==
			       sceAgcDcbSetShRegistersIndirectGetSize(4) &&
		       MOVED(sceAgcDcbSetUcRegistersIndirect(&c, pairs, 4)) == sceAgcDcbSetUcRegistersIndirectGetSize(4),
	       1);
	expect("sibling: CbSetShRegistersDirect writes CbSetShRegistersDirectGetSize (2 registers)",
	       MOVED(sceAgcCbSetShRegistersDirect(&c, pairs, 2)), sceAgcCbSetShRegistersDirectGetSize(2));
	expect("sibling: DcbWriteData writes DcbWriteDataGetSize (3 dwords)",
	       MOVED(sceAgcDcbWriteData(&c, 5, 0, 0x1000, data, 3, 0, 0)), sceAgcDcbWriteDataGetSize(3));
}

static int size_stops(int which, uint32_t arg)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		if (which == 0)
			sceAgcDcbEventWriteGetSize((uint8_t)arg);
		else
			sceAgcCbSetShRegistersDirectGetSize(arg);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void test_lot12a(void)
{
	check_sibling_sizes();
	expect("WaitOnAddressGetSize: size 1 is 64, size 2 is 0 (AnyPS5)",
	       sceAgcDcbWaitOnAddressGetSize(1) == 64 && sceAgcAcbWaitOnAddressGetSize(2) == 0, 1);
	expect("DcbEventWriteGetSize: 0x38 stops (the writer does not write it)", size_stops(0, 0x38), 7);
	expect("DcbEventWriteGetSize: 0x40 stops", size_stops(0, 0x40), 7);
	expect("DcbEventWriteGetSize control: 0x37 does not stop", size_stops(0, 0x37), 0);
	expect("CbSetShRegistersDirectGetSize: a size past 32 bits stops", size_stops(1, 0x15555556u), 7);
	expect("CbSetShRegistersDirectGetSize control: the largest that fits does not stop",
	       size_stops(1, 0x15555555u), 0);
}

/*
 * Lot 12e: title D's 22 Dcb GetSize functions: AnyPS5's sizes for the two that take an argument (level
 * 2); then every sibling writer Ariel has must move the cursor by exactly the size answered; the ones
 * with no such writer: test_packet_lengths.
 */
uint32_t sceAgcDcbAtomicGdsGetSize(void), sceAgcDcbAtomicMemGetSize(void), sceAgcDcbCondExecGetSize(void),
	sceAgcDcbDrawIndexGetSize(void), sceAgcDcbDrawIndexIndirectGetSize(void),
	sceAgcDcbDrawIndexIndirectMultiGetSize(void), sceAgcDcbDrawIndexMultiInstancedGetSize(void),
	sceAgcDcbDrawIndexOffsetGetSize(void), sceAgcDcbDrawIndirectMultiGetSize(void),
	sceAgcDcbEndOcclusionQueryGetSize(void), sceAgcDcbGetLodStatsGetSize(void), sceAgcDcbPrimeUtcl2GetSize(void),
	sceAgcDcbQueueEndOfShaderActionGetSize(void), sceAgcDcbSetBaseDispatchIndirectArgsGetSize(void),
	sceAgcDcbSetBoolPredicationEnableGetSize(void), sceAgcDcbSetIndexBufferGetSize(void),
	sceAgcDcbSetIndexCountGetSize(void), sceAgcDcbSetIndexIndirectArgsGetSize(void),
	sceAgcDcbSetIndexSizeGetSize(void), sceAgcDcbSetZPassPredicationEnableGetSize(void);
uint32_t sceAgcDcbBeginOcclusionQueryGetSize(int32_t queryType);
uint64_t sceAgcDcbContextStateOpGetSize(uint32_t operation);

static void test_lot12e(void)
{
	expect("lot 12e: BeginOcclusionQueryGetSize 1 is 0x120, 2 and -1 are 0 (AnyPS5)",
	       sceAgcDcbBeginOcclusionQueryGetSize(1) == 0x120u && sceAgcDcbBeginOcclusionQueryGetSize(2) == 0 &&
		       sceAgcDcbBeginOcclusionQueryGetSize(-1) == 0,
	       1);
	expect("lot 12e: ContextStateOpGetSize 0..4 is 20, 108, 108, 128, 0 (64 bits; AnyPS5)",
	       sceAgcDcbContextStateOpGetSize(0) == 20u && sceAgcDcbContextStateOpGetSize(1) == 108u &&
		       sceAgcDcbContextStateOpGetSize(2) == 108u && sceAgcDcbContextStateOpGetSize(3) == 128u &&
		       sceAgcDcbContextStateOpGetSize(4) == 0u && sceAgcDcbContextStateOpGetSize(0xffffffffu) == 0u,
	       1);

	/* the sibling writers (ContextStateOp_0100's bytes against its size: test_ctx_ops) */
	struct cb c;
	static uint32_t word;
	const volatile void *ia = (const void *)(uintptr_t)0x1000;
	expect("sibling: DcbCondExec writes DcbCondExecGetSize",
	       MOVED(sceAgcDcbCondExec(&c, &word, 4)), sceAgcDcbCondExecGetSize());
	expect("sibling: DcbDrawIndex writes DcbDrawIndexGetSize",
	       MOVED(sceAgcDcbDrawIndex(&c, 3, ia, 0)), sceAgcDcbDrawIndexGetSize());
	expect("sibling: DcbDrawIndexIndirect writes DcbDrawIndexIndirectGetSize",
	       MOVED(sceAgcDcbDrawIndexIndirect(&c, 0, 0)), sceAgcDcbDrawIndexIndirectGetSize());
	expect("sibling: DcbDrawIndexIndirectMulti writes DcbDrawIndexIndirectMultiGetSize",
	       MOVED(sceAgcDcbDrawIndexIndirectMulti(&c, 0, 0, 1, NULL, 20, 0)), sceAgcDcbDrawIndexIndirectMultiGetSize());
	expect("sibling: DcbDrawIndirectMulti writes DcbDrawIndirectMultiGetSize",
	       MOVED(sceAgcDcbDrawIndirectMulti(&c, 0, 0, 1, NULL, 16, 0)), sceAgcDcbDrawIndirectMultiGetSize());
	expect("sibling: DcbDrawIndexMultiInstanced writes DcbDrawIndexMultiInstancedGetSize",
	       MOVED(sceAgcDcbDrawIndexMultiInstanced(&c, 3, ia, NULL, 1, 0)), sceAgcDcbDrawIndexMultiInstancedGetSize());
	expect("sibling: DcbDrawIndexOffset writes DcbDrawIndexOffsetGetSize",
	       MOVED(sceAgcDcbDrawIndexOffset(&c, 0, 3, 0)), sceAgcDcbDrawIndexOffsetGetSize());
	expect("sibling: DcbSetIndexBuffer writes DcbSetIndexBufferGetSize",
	       MOVED(sceAgcDcbSetIndexBuffer(&c, 0x1000)), sceAgcDcbSetIndexBufferGetSize());
	expect("sibling: DcbSetIndexCount writes DcbSetIndexCountGetSize",
	       MOVED(sceAgcDcbSetIndexCount(&c, 3)), sceAgcDcbSetIndexCountGetSize());
	expect("sibling: DcbSetIndexSize and _0600 write DcbSetIndexSizeGetSize",
	       MOVED(sceAgcDcbSetIndexSize(&c, 1, 0)) == sceAgcDcbSetIndexSizeGetSize() &&
		       MOVED(sceAgcDcbSetIndexSize_0600(&c, 1, 0, 0)) == sceAgcDcbSetIndexSizeGetSize(),
	       1);
}

/*
 * Lot 12b (research/libSceAgc-spec/batch-1a-batch-3-lots-12a-12b.md, "Lot 12b"): AnyPS5's
 * words for the writers its reading alone covers, the stops, and each new writer moving the cursor by
 * its GetSize. The packets field by field: test_own_packets.
 */
struct rp { uint32_t offset, value; };
uint32_t *sceAgcCbBranch(struct cb *buf, uint8_t mode, uint8_t cmp, const volatile uint64_t *address, uint64_t mask,
			 uint64_t ref, uint8_t cp1, const volatile uint32_t *b1, uint32_t s1, uint8_t cp2,
			 const volatile uint32_t *b2, uint32_t s2);
uint32_t *sceAgcCbCondWrite(struct cb *buf, uint32_t cmp, uint32_t space, const volatile void *waddr, uint32_t data,
			    const volatile void *paddr, uint32_t ref, uint32_t mask);
uint32_t *sceAgcCbSetUcRegisterRangeDirect(struct cb *buf, uint32_t offset, const uint32_t *values, uint32_t n);
uint32_t *sceAgcCbSetUcRegistersDirect(struct cb *buf, const volatile void *regs, uint32_t n);
uint32_t *sceAgcDcbCopyData(struct cb *buf, uint8_t dst, uint8_t dcp, uint64_t daddr, uint8_t src, uint8_t scp,
			    uint64_t saddr, uint8_t item, uint8_t wc);
uint32_t *sceAgcAcbCopyData(struct cb *buf, uint8_t dst, uint8_t dcp, uint64_t daddr, uint8_t src, uint8_t scp,
			    uint64_t saddr, uint8_t item, uint8_t wc);
uint32_t sceAgcAcbCopyDataGetSize(void);
uint32_t *sceAgcDcbRewind(struct cb *buf, uint32_t state);
uint32_t *sceAgcDcbSetCxRegisterDirect(struct cb *buf, struct rp reg);
uint32_t *sceAgcDcbSetShRegisterDirect(struct cb *buf, struct rp reg);
uint32_t *sceAgcDcbSetUcRegisterDirect(struct cb *buf, struct rp reg);
#define U32P(x) ((const volatile uint32_t *)(uintptr_t)(x))
#define RP(o, v) ((struct rp){ (o), (v) })

static int lot12b_stops(int which, unsigned arg)
{
	static uint32_t mem[32];
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = mem;
	c.top = c.cursor_down = mem + 32;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		if (which == 0)         /* cache policy 1 */
			sceAgcCbBranch(&c, 1, 3, NULL, 0, 0, (uint8_t)arg, U32P(0x1000), 4, 0, NULL, 0);
		else if (which == 1)    /* size 2 */
			sceAgcCbBranch(&c, 1, 3, NULL, 0, 0, 0, NULL, 0, 0, U32P(0x1000), arg);
		else if (which == 2)    /* buffer 1's address */
			sceAgcCbBranch(&c, 1, 3, NULL, 0, 0, 0, U32P(arg), 4, 0, NULL, 0);
		else if (which == 3)    /* item size */
			sceAgcDcbCopyData(&c, 10, 0, 0x1000, 10, 0, 0x2000, (uint8_t)arg, 0);
		else if (which == 4)    /* write confirm */
			sceAgcDcbCopyData(&c, 10, 0, 0x1000, 10, 0, 0x2000, 0, (uint8_t)arg);
		else                    /* the compute form: write confirm */
			sceAgcAcbCopyData(&c, 5, 0, 0x1000, 9, 0, 0, 1, (uint8_t)arg);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void test_lot12b(void)
{
	struct cb c;
	uint32_t *p;
	/* AnyPS5's words (Command/src/Control.cpp WriteRewind; Cb/src/Registers.cpp) */
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbRewind(&c, 3);
	expect("DcbRewind: REWIND, VALID from bit 0 of the state", p[0] == 0xc0005900u && p[1] == 0x80000000u, 1);
	expect("DcbRewind control: state 2 leaves VALID clear", sceAgcDcbRewind(&c, 2)[1], 0);
	static const uint32_t pairs[4] = { 0x242, 4, 0x10343, 7 };
	cb_init(&c, g_mem, 64);
	p = sceAgcCbSetUcRegistersDirect(&c, pairs, 2);
	expect("UcRegistersDirect: one SET_UCONFIG_REG each, offsets to 16 bits",
	       p[0] == 0xc0017900u && p[1] == 0x242u && p[2] == 4u && p[3] == 0xc0017900u && p[4] == 0x343u &&
		       p[5] == 7u, 1);
	expect("UcRegistersDirect: 0 registers write nothing",
	       sceAgcCbSetUcRegistersDirect(&c, NULL, 0) == c.cursor_up, 1);
	static const uint32_t vals[3] = { 0xa, 0xb, 0xc };
	cb_init(&c, g_mem, 64);
	p = sceAgcCbSetUcRegisterRangeDirect(&c, 0x2c0, vals, 3);
	expect("UcRegisterRangeDirect: 3 values after the offset",
	       p[0] == 0xc0037900u && p[1] == 0x2c0u && p[2] == 0xau && p[4] == 0xcu, 1);
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbCopyData(&c, 10, 0, 0x1000, 3, 0, 0x2000, 1, 1);
	expect("DcbCopyData: src bit 0 is ENGINE_SEL, item size COUNT_SEL, confirm WR_CONFIRM (AnyPS5)",
	       p[1], 0x40110501u);

	expect("CbBranch: cache policy 4 stops", lot12b_stops(0, 4), 7);
	expect("CbBranch control: cache policy 3 does not stop", lot12b_stops(0, 3), 0);
	expect("CbBranch: a size past 20 bits stops", lot12b_stops(1, 0x100000u), 7);
	expect("CbBranch control: 0xfffff does not stop", lot12b_stops(1, 0xfffffu), 0);
	expect("CbBranch: an unaligned buffer stops", lot12b_stops(2, 0x1002u), 7);
	expect("DcbCopyData: item size 2 stops", lot12b_stops(3, 2), 7);
	expect("DcbCopyData: write confirm 2 stops", lot12b_stops(4, 2), 7);
	expect("AcbCopyData: write confirm 2 stops", lot12b_stops(5, 2), 7);
	expect("AcbCopyData control: write confirm 1 does not stop", lot12b_stops(5, 1), 0);
	/* an immediate wider than its 32-bit item: the 64 bits as given (the CP reads the low dword) */
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbCopyData(&c, 10, 0, 0x1000, 10, 0, 0x1234567890ull, 0, 0);
	expect("copy: a graphics immediate past 32 bits, whole", p[1] == 0x505u && p[2] == 0x34567890u && p[3] == 0x12u, 1);
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbCopyData(&c, 5, 0, 0x1000, 5, 0, 0x1234567890ull, 0, 0);
	expect("copy: a compute immediate past 32 bits, whole", p[1] == 0x505u && p[2] == 0x34567890u && p[3] == 0x12u, 1);

	/*
	 * Rule 5: title C's call (eboot.bin+0x5e60104: a GPU timestamp, src 9, 64-bit item) against the
	 * words RADV writes for a TOP_OF_PIPE timestamp (radv_query.c radv_write_timestamp ->
	 * ac_emit_cp_copy_data(COPY_DATA_TIMESTAMP, COPY_DATA_DST_MEM, 0, va, WR_CONFIRM | COUNT_SEL):
	 * PKT3(COPY_DATA, 4), SRC_SEL 9 | DST_SEL 5 << 8 | COUNT_SEL | WR_CONFIRM, src 0, va). Ariel is
	 * given RADV's destination (5) and confirm so the six words must agree; the control writes the
	 * same arguments with the graphics form, whose selector shift RADV's words do not have.
	 */
	static const uint32_t radv_ts[6] = { 0xc0044000u, 0x00110509u, 0, 0, 0x89abcde0u, 0x12u };
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbCopyData(&c, 5, 0, 0x1289abcde0ull, 9, 0, 0, 1, 1);
	expect("AcbCopyData: a timestamp copy is RADV's six words", !memcmp(p, radv_ts, sizeof radv_ts), 1);
	p = sceAgcDcbCopyData(&c, 5, 0, 0x1289abcde0ull, 9, 0, 0, 1, 1);
	expect("AcbCopyData control: the graphics form's words differ from RADV's", !memcmp(p, radv_ts, sizeof radv_ts),
	       0);
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbCopyData(&c, 2, 3, 0x1000, 9, 3, 0, 1, 0);
	expect("AcbCopyData: title C's arguments: TIMESTAMP to TC_L2, 64 bits, policies 3", p[1], 0x06016209u);

	/* the new writers move the cursor by their GetSize (lot 12a's contract) */
	static uint32_t one[4];
	expect("sibling: CbBranch writes CbBranchGetSize",
	       MOVED(sceAgcCbBranch(&c, 1, 3, NULL, 0, 0, 0, one, 4, 0, NULL, 0)), sceAgcCbBranchGetSize());
	expect("sibling: CbCondWrite writes CbCondWriteGetSize",
	       MOVED(sceAgcCbCondWrite(&c, 3, 1, one, 1, one, 0, ~0u)), sceAgcCbCondWriteGetSize());
	expect("sibling: CbSetUcRegisterRangeDirect writes its GetSize (3 values)",
	       MOVED(sceAgcCbSetUcRegisterRangeDirect(&c, 0x2c0, vals, 3)), sceAgcCbSetUcRegisterRangeDirectGetSize(3));
	expect("sibling: CbSetUcRegistersDirect writes its GetSize (2 registers)",
	       MOVED(sceAgcCbSetUcRegistersDirect(&c, pairs, 2)), sceAgcCbSetUcRegistersDirectGetSize(2));
	expect("sibling: DcbCopyData writes DcbCopyDataGetSize",
	       MOVED(sceAgcDcbCopyData(&c, 10, 0, 0x1000, 10, 0, 0x2000, 0, 0)), sceAgcDcbCopyDataGetSize());
	expect("sibling: AcbCopyData writes AcbCopyDataGetSize",
	       MOVED(sceAgcAcbCopyData(&c, 5, 0, 0x1000, 9, 0, 0, 1, 0)), sceAgcAcbCopyDataGetSize());
	expect("sibling: DcbRewind writes DcbRewindGetSize", MOVED(sceAgcDcbRewind(&c, 1)), sceAgcDcbRewindGetSize());
	expect("sibling: DcbSet{Cx,Sh,Uc}RegisterDirect write their GetSize",
	       MOVED(sceAgcDcbSetCxRegisterDirect(&c, RP(0x10, 0))) == sceAgcDcbSetCxRegisterDirectGetSize() &&
		       MOVED(sceAgcDcbSetShRegisterDirect(&c, RP(0x8c, 0))) == sceAgcDcbSetShRegisterDirectGetSize() &&
		       MOVED(sceAgcDcbSetUcRegisterDirect(&c, RP(0x242, 4))) == sceAgcDcbSetUcRegisterDirectGetSize(),
	       1);
}

/* lot 12d-3: the patches, SetNop and the packet predicate (research/libSceAgc-spec/lots-12c-12d.md, "Lot 12d-3") */
int sceAgcJumpPatchSetTarget_0300(uint32_t *cmd, uint8_t cachePolicy, const volatile uint32_t *target, uint32_t n);
int sceAgcBranchPatchSetThenTarget_0300(uint32_t *cmd, uint8_t cachePolicy, const volatile uint32_t *target,
					uint32_t n);
int sceAgcSetCxRegIndirectPatchSetNumRegisters(uint32_t *cmd, uint32_t n);
uint32_t *sceAgcSetNop(struct cb *buf, uint32_t n);
int sceAgcSetPacketPredication(uint32_t *packet, uint32_t predication);
int sceAgcSetRangePredication(uint32_t *begin, const volatile uint32_t *end, uint32_t predication);

/* sceAgcSetRangePredication over a copy of `src` (n words), [begin + b, begin + e) in a child: the exit status */
static int range_stops(const uint32_t *src, unsigned n, unsigned b, unsigned e, uint32_t pred, int null_begin)
{
	static uint32_t w[16];
	memcpy(w, src, n * 4);
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		sceAgcSetRangePredication(null_begin ? NULL : w + b, w + e, pred);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
#define U64P(x) ((const volatile uint64_t *)(uintptr_t)(x))
#define JT(x) ((const uint32_t *)(uintptr_t)(x))

static int lot12d3_stops(int which, uint64_t arg)
{
	static uint32_t mem[32];
	struct cb c;
	cb_init(&c, mem, 32);
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		uint32_t *j = sceAgcDcbJump(&c, 0, 0, JT(0x1000), 4);
		uint32_t *b = sceAgcCbBranch(&c, 1, 3, NULL, 0, 0, 0, U32P(0x1000), 4, 0, NULL, 0);
		static const uint32_t pairs[2] = { 0x10, 0 };
		uint32_t *l = sceAgcDcbSetCxRegistersIndirect(&c, pairs, 1);
		if (which == 0)         /* the jump patch's cache policy */
			sceAgcJumpPatchSetTarget_0300(j, (uint8_t)arg, U32P(0x2000), 4);
		else if (which == 1)    /* its size */
			sceAgcJumpPatchSetTarget_0300(j, 0, U32P(0x2000), (uint32_t)arg);
		else if (which == 2)    /* its target */
			sceAgcJumpPatchSetTarget_0300(j, 0, U32P(arg), 4);
		else if (which == 3)    /* a jump patch on the branch packet, or on dword arg of it */
			sceAgcJumpPatchSetTarget_0300(b + arg, 0, U32P(0x2000), 4);
		else if (which == 4)    /* the branch patch's target */
			sceAgcBranchPatchSetThenTarget_0300(b, 0, U32P(arg), 4);
		else if (which == 5)    /* a branch patch on the jump packet (arg 1) or the branch (0) */
			sceAgcBranchPatchSetThenTarget_0300(arg ? j : b, 0, U32P(0x2000), 4);
		else if (which == 6)    /* the count patch's count */
			sceAgcSetCxRegIndirectPatchSetNumRegisters(l, (uint32_t)arg);
		else if (which == 7)    /* the count patch on the jump packet (arg 1) or the load (0) */
			sceAgcSetCxRegIndirectPatchSetNumRegisters(arg ? j : l, 1);
		else if (which == 8)    /* SetNop's size */
			sceAgcSetNop(&c, (uint32_t)arg);
		else if (which == 9)    /* the predicate's value */
			sceAgcSetPacketPredication(j, (uint32_t)arg);
		else {                  /* the predicate on a header word arg */
			static uint32_t w[2];
			w[0] = (uint32_t)arg;
			sceAgcSetPacketPredication(w, 1);
		}
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* a write into a buffer whose cursor_down is null (title C, board 20261112-125649-system-cq), or
 * (control) one whose cursor_down lies below cursor_up: the exit status */
static int null_down_stops(int control)
{
	static uint32_t mem[32];
	struct cb c;
	cb_init(&c, mem, 32);
	c.cursor_down = control ? mem : NULL;
	if (control)
		c.cursor_up = mem + 4;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		sceAgcSetNop(&c, 4);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void test_null_cursor_down(void)
{
	static uint32_t mem[8];
	struct cb c;
	cb_init(&c, mem, 8);
	c.cursor_down = NULL;
	uint32_t *p = sceAgcSetNop(&c, 8);
	expect("null cursor_down: the room runs to top (8 dwords written)", p == mem && c.cursor_up == mem + 8, 1);
	expect("null cursor_down: a write does not stop", null_down_stops(0), 0);
	expect("null cursor_down control: cursor_down below cursor_up still stops", null_down_stops(1), 7);
}

static void test_lot12d3(void)
{
	struct cb c;
	uint32_t *p;

	/* JumpPatchSetTarget_0300 on sceAgcDcbJump's packet: the target, IB_SIZE and CACHE_POLICY change,
	 * CHAIN and the constant bits (0x0f200000) stay */
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbJump(&c, 5, 3, JT(0x1000), 0x60);
	expect("jump patch: the writer's words first", p[3], 0x3f300060u);
	expect("jump patch: answers 0", sceAgcJumpPatchSetTarget_0300(p, 1, U32P(0x123456789abcull), 0xfffff), 0);
	expect("jump patch: the new target, size and policy; CHAIN and 0x0f200000 kept",
	       p[0] == 0xc0023f00u && p[1] == 0x56789abcu && p[2] == 0x1234u && p[3] == 0x1f3fffffu, 1);
	sceAgcJumpPatchSetTarget_0300(p, 0, U32P(0x2000), 8);
	expect("jump patch: the plain form's policy 0 clears bits 28-29", p[3], 0x0f300008u);
	{
		/* control: the patched packet equals what the writer writes for the same arguments */
		struct cb d;
		static uint32_t m2[8];
		cb_init(&d, m2, 8);
		uint32_t *q = sceAgcDcbJump(&d, 1, 3, JT(0x40000), 0x123);
		sceAgcJumpPatchSetTarget_0300(p, 3, U32P(0x40000), 0x123);
		expect("jump patch: the patched packet = DcbJump with the same arguments", !memcmp(p, q, 16), 1);
		sceAgcJumpPatchSetTarget_0300(p, 2, U32P(0x40000), 0x123);
		expect("jump patch control: a different policy is seen", !memcmp(p, q, 16), 0);
	}

	/* BranchPatchSetThenTarget_0300 on sceAgcCbBranch's packet: buffer 1 only */
	cb_init(&c, g_mem, 64);
	p = sceAgcCbBranch(&c, 2, 3, U64P(0x5000), ~0ull, 1, 0, U32P(0x1000), 4, 1, U32P(0x3000), 6);
	{
		uint32_t before[14];
		memcpy(before, p, sizeof before);
		expect("branch patch: answers 0", sceAgcBranchPatchSetThenTarget_0300(p, 2, U32P(0xaabbccdd00ull), 0x80), 0);
		expect("branch patch: buffer 1's address, size and policy",
		       p[8] == 0xbbccdd00u && p[9] == 0xaau && p[10] == 0x20000080u, 1);
		int same = 1;
		for (int i = 0; i < 14; i++)
			if (i < 8 || i > 10)
				same &= p[i] == before[i];
		expect("branch patch: every other word (buffer 2, the compare) unchanged", same, 1);
		struct cb d;
		static uint32_t m3[16];
		cb_init(&d, m3, 16);
		uint32_t *q = sceAgcCbBranch(&d, 2, 3, U64P(0x5000), ~0ull, 1, 2, U32P(0xaabbccdd00ull), 0x80, 1,
					     U32P(0x3000), 6);
		expect("branch patch: the patched packet = CbBranch with that buffer 1", !memcmp(p, q, 56), 1);
		q[10] ^= 1u;
		expect("branch patch control: one changed word is seen", !memcmp(p, q, 56), 0);
	}

	/* SetCxRegIndirectPatchSetNumRegisters: dw4 set, not added */
	static const uint32_t pairs[8] = { 0x10, 1, 0x11, 2, 0x12, 3, 0x13, 4 };
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbSetCxRegistersIndirect(&c, pairs, 4);
	expect("count patch: answers 0", sceAgcSetCxRegIndirectPatchSetNumRegisters(p, 2), 0);
	expect("count patch: the count is set (4 -> 2), the rest kept",
	       p[0] == 0xc0039f00u && p[3] == 0x80000000u && p[4] == 2u, 1);
	sceAgcSetCxRegIndirectPatchSetNumRegisters(p, 0x3fff);
	expect("count patch: 0x3fff is taken", p[4], 0x3fffu);

	/* SetNop: CbNop's words, for the header-only and a longer NOP */
	{
		static uint32_t m4[16], m5[16];
		struct cb d, e;
		cb_init(&d, m4, 16);
		cb_init(&e, m5, 16);
		for (unsigned i = 0; i < 16; i++)
			m4[i] = m5[i] = 0xdeadbeefu;
		uint32_t *a = sceAgcSetNop(&d, 1), *b = sceAgcCbNop(&e, 1);
		expect("SetNop 1: the header-only NOP, as CbNop", a[0] == 0xffff1000u && b[0] == a[0], 1);
		a = sceAgcSetNop(&d, 5);
		b = sceAgcCbNop(&e, 5);
		expect("SetNop 5: CbNop's five words", !memcmp(a, b, 20) && a[0] == 0xc0031000u && a[4] == 0, 1);
		expect("SetNop: the cursor moves by the size (1 + 5)", d.cursor_up - m4, 6);
		expect("SetNop: the next word is untouched", m4[6], 0xdeadbeefu);
	}

	/* SetPacketPredication: header bit 0 set and cleared, the rest kept */
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbJump(&c, 0, 0, JT(0x1000), 4);
	expect("predication: answers 0", sceAgcSetPacketPredication(p, 1), 0);
	expect("predication: PREDICATE set (mesa sid.h PKT3_PREDICATE)", p[0], 0xc0023f01u);
	sceAgcSetPacketPredication(p, 0);
	expect("predication: cleared again", p[0], 0xc0023f00u);

	/* SetRangePredication (title E): every type-3 header of [begin, end) marked, the one-dword NOP skipped */
	{
		uint32_t r[16], *q = r;
		struct cb d;
		cb_init(&d, r, 16);
		uint32_t *j = sceAgcDcbJump(&d, 0, 0, JT(0x1000), 4);         /* 4 words */
		uint32_t *n1 = sceAgcSetNop(&d, 1);                            /* the one-dword NOP */
		uint32_t *n5 = sceAgcSetNop(&d, 5);                            /* a counted NOP, 5 words */
		unsigned used = (unsigned)(d.cursor_up - r);
		uint32_t before[16];
		memcpy(before, r, sizeof before);
		expect("range: answers 0", sceAgcSetRangePredication(q, r + used, 1), 0);
		expect("range: the jump's header marked", j[0], before[j - r] | 1u);
		expect("range: the counted NOP's header marked", n5[0], before[n5 - r] | 1u);
		expect("range: the one-dword NOP left as written", n1[0], 0xffff1000u);
		int body = 1;
		for (unsigned k = 0; k < used; k++)
			if (r + k != j && r + k != n5)
				body &= r[k] == before[k];
		expect("range: every other word untouched (the walk by count + 2)", body, 1);
		sceAgcSetRangePredication(q, r + used, 0);
		expect("range: predication 0 clears them again", memcmp(r, before, used * 4), 0);
		expect("range: an empty range answers 0, nothing changed",
		       sceAgcSetRangePredication(q, q, 1) == 0 && !memcmp(r, before, used * 4), 1);

		/* stops, each with a control that does not stop */
		expect("range: predication 2 stops", range_stops(before, used, 0, used, 2, 0), 7);
		expect("range control: predication 1 does not stop", range_stops(before, used, 0, used, 1, 0), 0);
		expect("range: a null begin stops", range_stops(before, used, 0, used, 1, 1), 7);
		expect("range: begin past end stops", range_stops(before, used, 4, 0, 1, 0), 7);
		expect("range: a packet past the end stops", range_stops(before, used, 0, used - 1, 1, 0), 7);
		expect("range control: the end at a packet's end does not stop", range_stops(before, used, 0, 4, 1, 0), 0);
		static const uint32_t t2[2] = { 0x80000000u, 0xffff1000u }, t0[2] = { 0x00000000u, 0 };
		expect("range: a type-2 word stops", range_stops(t2, 2, 0, 2, 1, 0), 7);
		expect("range control: the type-2 word left out does not stop", range_stops(t2, 2, 1, 2, 1, 0), 0);
		expect("range: a type-0 header stops", range_stops(t0, 2, 0, 2, 1, 0), 7);
	}

	/* stops, each with a control that does not stop */
	expect("jump patch: cache policy 4 stops", lot12d3_stops(0, 4), 7);
	expect("jump patch control: cache policy 3 does not stop", lot12d3_stops(0, 3), 0);
	expect("jump patch: a size past 20 bits stops", lot12d3_stops(1, 0x100000u), 7);
	expect("jump patch: a null target stops", lot12d3_stops(2, 0), 7);
	expect("jump patch: an unaligned target stops", lot12d3_stops(2, 0x2002), 7);
	expect("jump patch: the branch packet stops", lot12d3_stops(3, 0), 7);
	expect("branch patch: an unaligned target stops", lot12d3_stops(4, 0x2001), 7);
	expect("branch patch control: an aligned one does not stop", lot12d3_stops(4, 0x2004), 0);
	expect("branch patch: the jump packet stops", lot12d3_stops(5, 1), 7);
	expect("branch patch control: the branch packet does not stop", lot12d3_stops(5, 0), 0);
	expect("count patch: a count past 14 bits stops", lot12d3_stops(6, 0x4000), 7);
	expect("count patch: the jump packet stops", lot12d3_stops(7, 1), 7);
	expect("count patch control: the load packet does not stop", lot12d3_stops(7, 0), 0);
	expect("SetNop: size 0 stops", lot12d3_stops(8, 0), 7);
	expect("SetNop: size 0x4002 stops", lot12d3_stops(8, 0x4002), 7);
	expect("SetNop control: size 2 does not stop", lot12d3_stops(8, 2), 0);
	expect("predication: a value of 2 stops", lot12d3_stops(9, 2), 7);
	expect("predication: a type-2 header stops", lot12d3_stops(10, 0x80000000u), 7);
	expect("predication: the header-only NOP stops", lot12d3_stops(10, 0xffff1000u), 7);
	expect("predication control: a type-3 header does not stop", lot12d3_stops(10, 0xc0001000u), 0);
}

/* lot 12f: four patches title D imports (research/libSceAgc-spec/lots-12c-12d.md, "Lot 12f") */
int sceAgcBranchPatchSetElseTarget_0300(uint32_t *cmd, uint8_t cachePolicy, const volatile uint32_t *target,
					uint32_t n);
int sceAgcBranchPatchSetCompareAddress(uint32_t *cmd, const volatile uint64_t *compareAddress);
int sceAgcSetShRegIndirectPatchSetNumRegisters(uint32_t *cmd, uint32_t n);
int sceAgcSetUcRegIndirectPatchSetNumRegisters(uint32_t *cmd, uint32_t n);

static int lot12f_stops(int which, uint64_t arg)
{
	static uint32_t mem[48];
	struct cb c;
	cb_init(&c, mem, 48);
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		uint32_t *j = sceAgcDcbJump(&c, 0, 0, JT(0x1000), 4);
		uint32_t *b = sceAgcCbBranch(&c, 1, 3, NULL, 0, 0, 0, U32P(0x1000), 4, 0, U32P(0x3000), 4);
		static const uint32_t pairs[2] = { 0x8c, 0 };
		uint32_t *sh = sceAgcDcbSetShRegistersIndirect(&c, pairs, 1);
		uint32_t *uc = sceAgcDcbSetUcRegistersIndirect(&c, pairs, 1);
		if (which == 0)         /* the else patch's cache policy */
			sceAgcBranchPatchSetElseTarget_0300(b, (uint8_t)arg, U32P(0x2000), 4);
		else if (which == 1)    /* its size */
			sceAgcBranchPatchSetElseTarget_0300(b, 0, U32P(0x2000), (uint32_t)arg);
		else if (which == 2)    /* its target */
			sceAgcBranchPatchSetElseTarget_0300(b, 0, U32P(arg), 4);
		else if (which == 3)    /* the else patch on the jump packet (arg 1) or the branch (0) */
			sceAgcBranchPatchSetElseTarget_0300(arg ? j : b, 0, U32P(0x2000), 4);
		else if (which == 4)    /* the compare patch on the jump packet (arg 1) or the branch (0) */
			sceAgcBranchPatchSetCompareAddress(arg ? j : b, U64P(0x5000));
		else if (which == 5)    /* the compare patch's address: none refused */
			sceAgcBranchPatchSetCompareAddress(b, U64P(arg));
		else if (which == 6)    /* the Sh count */
			sceAgcSetShRegIndirectPatchSetNumRegisters(sh, (uint32_t)arg);
		else if (which == 7)    /* the Uc count */
			sceAgcSetUcRegIndirectPatchSetNumRegisters(uc, (uint32_t)arg);
		else if (which == 8)    /* the Sh patch on the Uc packet (arg 1) or its own (0) */
			sceAgcSetShRegIndirectPatchSetNumRegisters(arg ? uc : sh, 1);
		else                    /* the Uc patch on the Sh packet (arg 1) or its own (0) */
			sceAgcSetUcRegIndirectPatchSetNumRegisters(arg ? sh : uc, 1);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void test_lot12f(void)
{
	struct cb c;
	uint32_t *p;

	/* BranchPatchSetElseTarget_0300: buffer 2 only (dw11-13), equal to CbBranch with that buffer 2 */
	cb_init(&c, g_mem, 64);
	p = sceAgcCbBranch(&c, 2, 3, U64P(0x5000), ~0ull, 1, 1, U32P(0x1000), 4, 0, U32P(0x3000), 6);
	{
		uint32_t before[14];
		memcpy(before, p, sizeof before);
		expect("else patch: answers 0", sceAgcBranchPatchSetElseTarget_0300(p, 3, U32P(0x77665544330ull), 0xfffff), 0);
		expect("else patch: buffer 2's address, size and policy",
		       p[11] == 0x65544330u && p[12] == 0x776u && p[13] == 0x300fffffu, 1);
		int same = 1;
		for (int i = 0; i < 11; i++)
			same &= p[i] == before[i];
		expect("else patch: every other word (buffer 1, the compare) unchanged", same, 1);
		struct cb d;
		static uint32_t m6[16];
		cb_init(&d, m6, 16);
		uint32_t *q = sceAgcCbBranch(&d, 2, 3, U64P(0x5000), ~0ull, 1, 1, U32P(0x1000), 4, 3,
					     U32P(0x77665544330ull), 0xfffff);
		expect("else patch: the patched packet = CbBranch with that buffer 2", !memcmp(p, q, 56), 1);
		sceAgcBranchPatchSetElseTarget_0300(p, 2, U32P(0x77665544330ull), 0xfffff);
		expect("else patch control: a different policy is seen", !memcmp(p, q, 56), 0);
		expect("else patch: policy 2 replaces 3 in bits 28-29", p[13], 0x200fffffu);

		/* BranchPatchSetCompareAddress: dw2-3 only, low three bits cleared as the writer does */
		memcpy(before, p, sizeof before);
		expect("compare patch: answers 0", sceAgcBranchPatchSetCompareAddress(p, U64P(0x12345a5a5a5full)), 0);
		expect("compare patch: the address with bits 0-2 cleared",
		       p[2] == 0x5a5a5a58u && p[3] == 0x1234u, 1);
		same = 1;
		for (int i = 0; i < 14; i++)
			if (i != 2 && i != 3)
				same &= p[i] == before[i];
		expect("compare patch: every other word unchanged", same, 1);
		cb_init(&d, m6, 16);
		q = sceAgcCbBranch(&d, 2, 3, U64P(0x12345a5a5a5full), ~0ull, 1, 1, U32P(0x1000), 4, 2,
				   U32P(0x77665544330ull), 0xfffff);
		expect("compare patch: the patched packet = CbBranch with that compare address", !memcmp(p, q, 56), 1);
		sceAgcBranchPatchSetCompareAddress(p, U64P(0x5000));
		expect("compare patch control: a different address is seen", !memcmp(p, q, 56), 0);
	}

	/* Set{Sh,Uc}RegIndirectPatchSetNumRegisters: dw4 set, not added; header and dw3 kept */
	static const uint32_t pairs[8] = { 0x8c, 1, 0x8d, 2, 0x8e, 3, 0x8f, 4 };
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbSetShRegistersIndirect(&c, pairs, 4);
	uint32_t h = p[0], d3 = p[3];
	expect("Sh count patch: answers 0", sceAgcSetShRegIndirectPatchSetNumRegisters(p, 3), 0);
	expect("Sh count patch: 4 -> 3, header and dw3 kept", p[0] == h && p[3] == d3 && p[4] == 3u, 1);
	expect("Sh count patch: the header is LOAD_SH_REG_INDEX (0x63)", (p[0] >> 8) & 0xffu, 0x63u);
	sceAgcSetShRegIndirectPatchSetNumRegisters(p, 0x3fff);
	expect("Sh count patch: 0x3fff is taken", p[4], 0x3fffu);
	p = sceAgcDcbSetUcRegistersIndirect(&c, pairs, 4);
	h = p[0];
	d3 = p[3];
	expect("Uc count patch: answers 0", sceAgcSetUcRegIndirectPatchSetNumRegisters(p, 1), 0);
	expect("Uc count patch: 4 -> 1, header and dw3 kept", p[0] == h && p[3] == d3 && p[4] == 1u, 1);
	expect("Uc count patch: the header is LOAD_UCONFIG_REG_INDEX (0x64)", (p[0] >> 8) & 0xffu, 0x64u);

	/* stops, each with a control that does not stop */
	expect("else patch: cache policy 4 stops", lot12f_stops(0, 4), 7);
	expect("else patch control: cache policy 3 does not stop", lot12f_stops(0, 3), 0);
	expect("else patch: a size past 20 bits stops", lot12f_stops(1, 0x100000u), 7);
	expect("else patch: an unaligned target stops", lot12f_stops(2, 0x2002), 7);
	expect("else patch: a null target stops", lot12f_stops(2, 0), 7);
	expect("else patch: the jump packet stops", lot12f_stops(3, 1), 7);
	expect("else patch control: the branch packet does not stop", lot12f_stops(3, 0), 0);
	expect("compare patch: the jump packet stops", lot12f_stops(4, 1), 7);
	expect("compare patch control: the branch packet does not stop", lot12f_stops(4, 0), 0);
	expect("compare patch: an unaligned address does not stop (the writer takes one)", lot12f_stops(5, 0x5003), 0);
	expect("compare patch: a null address does not stop (the writer takes one)", lot12f_stops(5, 0), 0);
	expect("Sh count patch: a count past 14 bits stops", lot12f_stops(6, 0x4000), 7);
	expect("Uc count patch: a count past 14 bits stops", lot12f_stops(7, 0x4000), 7);
	expect("Sh count patch: the Uc packet stops", lot12f_stops(8, 1), 7);
	expect("Sh count patch control: its own packet does not stop", lot12f_stops(8, 0), 0);
	expect("Uc count patch: the Sh packet stops", lot12f_stops(9, 1), 7);
	expect("Uc count patch control: its own packet does not stop", lot12f_stops(9, 0), 0);
}

/* lot 12g: seven patches title D imports whose writers Ariel has (lots-12c-12d.md, "Lot 12g") */
int sceAgcCondExecPatchSetCommandAddress(uint32_t *cmd, const volatile uint32_t *command);
int sceAgcCondExecPatchSetEnd(uint32_t *cmd, const volatile uint32_t *buffer);
int sceAgcAsyncCondExecPatchSetCommandAddress(uint32_t *cmd, const volatile uint32_t *command);
int sceAgcAsyncCondExecPatchSetEnd(uint32_t *cmd, const volatile uint32_t *buffer);
int sceAgcRewindPatchSetRewindState(uint32_t *cmd, uint8_t state);
int sceAgcAsyncRewindPatchSetRewindState(uint32_t *cmd, uint8_t state);
int sceAgcDmaDataPatchSetSrcAddressOrOffsetOrImmediate(uint32_t *cmd, uint64_t address);
uint32_t *sceAgcAcbCondExec(struct cb *buf, const volatile uint32_t *address, uint32_t n);
uint32_t *sceAgcAcbRewind(struct cb *buf, uint32_t initialState);

static int lot12g_stops(int which, uint64_t arg)
{
	static uint32_t mem[48];
	struct cb c;
	cb_init(&c, mem, 48);
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		uint32_t *ce = sceAgcDcbCondExec(&c, U32P(0x1000), 1);
		uint32_t *ace = sceAgcAcbCondExec(&c, U32P(0x1000), 1);
		uint32_t *rw = sceAgcDcbRewind(&c, 0);
		uint32_t *arw = sceAgcAcbRewind(&c, 0);
		uint32_t *dma = sceAgcDcbDmaData(&c, 0, 0, 0, 0x1000, 0, 0, 0x2000, 4, 0, 0, 0);
		if (which == 0)         /* the address patch on the rewind (arg 1) or its own packet (0) */
			sceAgcCondExecPatchSetCommandAddress(arg ? rw : ce, U32P(0x4000));
		else if (which == 1)    /* the address patch's address: none refused */
			sceAgcCondExecPatchSetCommandAddress(ce, U32P(arg));
		else if (which == 2)    /* the end, as a byte offset from the packet's end (cmd + 5) */
			sceAgcCondExecPatchSetEnd(ce, U32P((uintptr_t)(ce + 5) + (int64_t)arg));
		else if (which == 3)    /* the end patch on the DMA packet (arg 1) or its own (0) */
			sceAgcCondExecPatchSetEnd(arg ? dma : ce, ce + 5);
		else if (which == 4)    /* the async address patch on the async rewind (arg 1) or the Acb COND_EXEC */
			sceAgcAsyncCondExecPatchSetCommandAddress(arg ? arw : ace, U32P(0x4000));
		else if (which == 5)    /* the async end, as a byte offset from the packet's end */
			sceAgcAsyncCondExecPatchSetEnd(ace, U32P((uintptr_t)(ace + 5) + (int64_t)arg));
		else if (which == 6)    /* the rewind state */
			sceAgcRewindPatchSetRewindState(rw, (uint8_t)arg);
		else if (which == 7)    /* the rewind patch on the COND_EXEC (arg 1) or its own (0) */
			sceAgcRewindPatchSetRewindState(arg ? ce : rw, 1);
		else if (which == 8)    /* the async rewind state */
			sceAgcAsyncRewindPatchSetRewindState(arw, (uint8_t)arg);
		else                    /* the source patch on the COND_EXEC (arg 1) or the DMA (0) */
			sceAgcDmaDataPatchSetSrcAddressOrOffsetOrImmediate(arg ? ce : dma, 0x5000);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void test_lot12g(void)
{
	struct cb c, d;
	static uint32_t m2[16];
	uint32_t *p, *q, before[7];
	int same;

	/* CondExecPatchSetCommandAddress: dw1-2 only, dw1[1:0] kept; equal to the writer with that address */
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbCondExec(&c, U32P(0x1000), 7);
	memcpy(before, p, 5 * 4);
	expect("cond-exec address patch: answers 0", sceAgcCondExecPatchSetCommandAddress(p, U32P(0x12346b6b6b6bull)), 0);
	expect("cond-exec address patch: low two bits cleared, high half whole",
	       p[1] == 0x6b6b6b68u && p[2] == 0x1234u, 1);
	expect("cond-exec address patch: header, dw3 and dw4 unchanged",
	       p[0] == before[0] && p[3] == before[3] && p[4] == before[4], 1);
	cb_init(&d, m2, 16);
	q = sceAgcDcbCondExec(&d, U32P(0x12346b6b6b6bull), 7);
	expect("cond-exec address patch: the patched packet = the writer with that address", !memcmp(p, q, 20), 1);
	sceAgcCondExecPatchSetCommandAddress(p, U32P(0x12346b6b6b70ull));
	expect("cond-exec address patch control: another address is seen", !memcmp(p, q, 20), 0);
	p[1] |= 2u;
	sceAgcCondExecPatchSetCommandAddress(p, U32P(0x2000));
	expect("cond-exec address patch: dw1[1:0] kept (both sources)", p[1], 0x2002u);

	/* CondExecPatchSetEnd: dw4 [13:0] = dwords from cmd + 5 to the end; dw4's other bits kept */
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbCondExec(&c, U32P(0x1000), 7);
	memcpy(before, p, 5 * 4);
	expect("cond-exec end patch: answers 0", sceAgcCondExecPatchSetEnd(p, p + 5 + 9), 0);
	expect("cond-exec end patch: 9 dwords after the packet", p[4], 9u);
	same = 1;
	for (int i = 0; i < 4; i++)
		same &= p[i] == before[i];
	expect("cond-exec end patch: dw0-3 unchanged", same, 1);
	cb_init(&d, m2, 16);
	q = sceAgcDcbCondExec(&d, U32P(0x1000), 9);
	expect("cond-exec end patch: the patched packet = the writer with that count", !memcmp(p, q, 20), 1);
	sceAgcCondExecPatchSetEnd(p, p + 5 + 8);
	expect("cond-exec end patch control: another count is seen", !memcmp(p, q, 20), 0);
	sceAgcCondExecPatchSetEnd(p, p + 5);
	expect("cond-exec end patch: the packet's own end gives 0", p[4], 0u);
	p[4] = 0xabc00000u;
	sceAgcCondExecPatchSetEnd(p, p + 5 + 0x3fff);
	expect("cond-exec end patch: 0x3fff taken, bits 14-31 kept", p[4], 0xabc03fffu);

	/* the Async pair on the Acb writer's packet: the same words */
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbCondExec(&c, U32P(0x1000), 7);
	expect("async cond-exec address patch: answers 0",
	       sceAgcAsyncCondExecPatchSetCommandAddress(p, U32P(0x12346b6b6b6bull)), 0);
	expect("async cond-exec end patch: answers 0", sceAgcAsyncCondExecPatchSetEnd(p, p + 5 + 9), 0);
	cb_init(&d, m2, 16);
	q = sceAgcAcbCondExec(&d, U32P(0x12346b6b6b6bull), 9);
	expect("async cond-exec patches: the patched packet = the Acb writer with that address and count",
	       !memcmp(p, q, 20), 1);

	/* RewindPatchSetRewindState: dw1 bit 31 only; equal to the writer with that state */
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbRewind(&c, 0);
	expect("rewind patch: answers 0", sceAgcRewindPatchSetRewindState(p, 1), 0);
	cb_init(&d, m2, 16);
	q = sceAgcDcbRewind(&d, 1);
	expect("rewind patch: the patched packet = the writer with state 1", !memcmp(p, q, 8), 1);
	expect("rewind patch: dw1 is VALID [31]", p[1], 0x80000000u);
	sceAgcRewindPatchSetRewindState(p, 0);
	expect("rewind patch control: state 0 is seen", !memcmp(p, q, 8), 0);
	expect("rewind patch: state 0 clears bit 31", p[1], 0u);
	p[1] = 0x1234u;
	sceAgcRewindPatchSetRewindState(p, 1);
	expect("rewind patch: dw1[30:0] kept (the stand-in)", p[1], 0x80001234u);
	p = sceAgcAcbRewind(&c, 0);
	expect("async rewind patch: answers 0", sceAgcAsyncRewindPatchSetRewindState(p, 1), 0);
	cb_init(&d, m2, 16);
	q = sceAgcAcbRewind(&d, 1);
	expect("async rewind patch: the patched packet = the Acb writer with state 1", !memcmp(p, q, 8), 1);

	/* DmaDataPatchSetSrcAddressOrOffsetOrImmediate: dw2-3 only; equal to the writer with that source */
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbDmaData(&c, 0, 0, 0, 0x1000, 0, 0, 0x2000, 4, 0, 0, 0);
	memcpy(before, p, 7 * 4);
	expect("DmaData source patch: answers 0", sceAgcDmaDataPatchSetSrcAddressOrOffsetOrImmediate(p, 0x1122334455667788ull),
	       0);
	expect("DmaData source patch: dw2-3", p[2] == 0x55667788u && p[3] == 0x11223344u, 1);
	same = 1;
	for (int i = 0; i < 7; i++)
		if (i != 2 && i != 3)
			same &= p[i] == before[i];
	expect("DmaData source patch: every other word unchanged", same, 1);
	cb_init(&d, m2, 16);
	q = sceAgcDcbDmaData(&d, 0, 0, 0, 0x1000, 0, 0, 0x1122334455667788ull, 4, 0, 0, 0);
	expect("DmaData source patch: the patched packet = the writer with that source", !memcmp(p, q, 28), 1);
	sceAgcDmaDataPatchSetSrcAddressOrOffsetOrImmediate(p, 0x2000);
	expect("DmaData source patch control: another source is seen", !memcmp(p, q, 28), 0);

	/* stops, each with a control that does not stop */
	expect("cond-exec address patch: the rewind packet stops", lot12g_stops(0, 1), 7);
	expect("cond-exec address patch control: its own packet does not stop", lot12g_stops(0, 0), 0);
	expect("cond-exec address patch: an unaligned address does not stop (the writer takes one)",
	       lot12g_stops(1, 0x4003), 0);
	expect("cond-exec address patch: a null address does not stop (the writer takes one)", lot12g_stops(1, 0), 0);
	expect("cond-exec end patch: an end before the packet's end stops", lot12g_stops(2, (uint64_t)-4), 7);
	expect("cond-exec end patch: an unaligned end stops", lot12g_stops(2, 6), 7);
	expect("cond-exec end patch: 0x4000 dwords stops", lot12g_stops(2, 0x4000 * 4), 7);
	expect("cond-exec end patch control: 0x3fff dwords does not stop", lot12g_stops(2, 0x3fff * 4), 0);
	expect("cond-exec end patch: the DMA packet stops", lot12g_stops(3, 1), 7);
	expect("cond-exec end patch control: its own packet does not stop", lot12g_stops(3, 0), 0);
	expect("async cond-exec address patch: the async rewind stops", lot12g_stops(4, 1), 7);
	expect("async cond-exec address patch control: the Acb COND_EXEC does not stop", lot12g_stops(4, 0), 0);
	expect("async cond-exec end patch: 0x4000 dwords stops", lot12g_stops(5, 0x4000 * 4), 7);
	expect("async cond-exec end patch control: 8 dwords does not stop", lot12g_stops(5, 8 * 4), 0);
	expect("rewind patch: state 2 stops", lot12g_stops(6, 2), 7);
	expect("rewind patch control: state 1 does not stop", lot12g_stops(6, 1), 0);
	expect("rewind patch: the COND_EXEC stops", lot12g_stops(7, 1), 7);
	expect("rewind patch control: its own packet does not stop", lot12g_stops(7, 0), 0);
	expect("async rewind patch: state 2 stops", lot12g_stops(8, 2), 7);
	expect("async rewind patch control: state 0 does not stop", lot12g_stops(8, 0), 0);
	expect("DmaData source patch: the COND_EXEC stops", lot12g_stops(9, 1), 7);
	expect("DmaData source patch control: the DMA packet does not stop", lot12g_stops(9, 0), 0);
}

/* lot 12h: ten patches on WRITE_DATA, the wait frame and RELEASE_MEM (lots-12c-12d.md, "Lot 12h"); the
 * writer sceAgcDcbSetIndexIndirectArgs is checked in test_own_packets */
int sceAgcWriteDataPatchSetDst(uint32_t *cmd, uint8_t dst);
int sceAgcWriteDataPatchSetCachePolicy(uint32_t *cmd, uint8_t cachePolicy);
int sceAgcAsyncWriteDataPatchSetDst(uint32_t *cmd, uint8_t dst);
int sceAgcAsyncWriteDataPatchSetCachePolicy(uint32_t *cmd, uint8_t cachePolicy);
int sceAgcAsyncWriteDataPatchSetAddressOrOffset(uint32_t *cmd, uint64_t address);
int sceAgcWaitRegMemPatchReference(uint32_t *cmd, uint32_t reference);
int sceAgcWaitRegMemPatchCompareFunction(uint32_t *cmd, uint8_t compareFunction);
int sceAgcQueueEndOfPipeActionPatchGcrCntl(uint32_t *cmd, uint16_t gcrControl);
int sceAgcQueueEndOfPipeActionPatchData(uint32_t *cmd, uint64_t data);
int sceAgcQueueEndOfPipeActionPatchType(uint32_t *cmd, uint8_t action);

static const uint32_t k_wd_data[2] = { 0x11111111u, 0x22222222u };

/* the packets the patches take, each from Ariel's writer (dst 10: DST_SEL 5, ME) */
#define L12H_WD(c, dst, cp, addr) sceAgcDcbWriteData(c, dst, cp, addr, k_wd_data, 2, 0, 1)
#define L12H_AWD(c, dst, cp, addr) sceAgcAcbWriteData(c, dst, cp, addr, k_wd_data, 2, 0, 1)
#define L12H_WAIT(c, size, cmp, ref) sceAgcDcbWaitRegMem(c, size, cmp, 0, 0, A(0x1000), ref, 0xffffffffu, 0x40)
#define L12H_RM(c, action, gcr, sel, data, intsel) \
	sceAgcCbReleaseMem(c, action, gcr, 1, 0, A(0x1000), sel, data, 0, 1, intsel, 0)

static int lot12h_stops(int which, uint64_t arg)
{
	static uint32_t mem[128];
	struct cb c;
	cb_init(&c, mem, 128);
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		uint32_t *wd = L12H_WD(&c, 10, 0, 0x1000);
		uint32_t *awd = L12H_AWD(&c, 5, 0, 0x1000);
		uint32_t *wt = L12H_WAIT(&c, 0, 3, 1);
		uint32_t *rm = L12H_RM(&c, 0x28, 0, 2, 0, 0);
		if (which == 0)         /* the dst patch on the RELEASE_MEM (arg 1) or its own packet (0) */
			sceAgcWriteDataPatchSetDst(arg ? rm : wd, 10);
		else if (which == 1)    /* the dst patch's value */
			sceAgcWriteDataPatchSetDst(wd, (uint8_t)arg);
		else if (which == 2) {  /* dw1 bit 31 set (arg 1) or clear (0) */
			if (arg)
				wd[1] |= 0x80000000u;
			sceAgcWriteDataPatchSetDst(wd, 4);
		} else if (which == 3)  /* the async dst patch's value */
			sceAgcAsyncWriteDataPatchSetDst(awd, (uint8_t)arg);
		else if (which == 4)    /* the cache-policy patch's value */
			sceAgcWriteDataPatchSetCachePolicy(wd, (uint8_t)arg);
		else if (which == 5)    /* the async policy patch on the wait frame (arg 1) or the Acb WRITE_DATA */
			sceAgcAsyncWriteDataPatchSetCachePolicy(arg ? wt : awd, 1);
		else if (which == 6)    /* the async address patch's address */
			sceAgcAsyncWriteDataPatchSetAddressOrOffset(awd, arg);
		else if (which == 7) {  /* the reference patch on the WRITE_DATA (1), another tag header (2), its own (0) */
			if (arg == 2)
				wt[0] = 0xc0027901u;
			sceAgcWaitRegMemPatchReference(arg == 1 ? wd : wt, 7);
		} else if (which == 8)  /* the compare-function patch's value */
			sceAgcWaitRegMemPatchCompareFunction(wt, (uint8_t)arg);
		else if (which == 9)    /* the GCR patch's value */
			sceAgcQueueEndOfPipeActionPatchGcrCntl(rm, (uint16_t)arg);
		else if (which == 10)   /* the type patch's value */
			sceAgcQueueEndOfPipeActionPatchType(rm, (uint8_t)arg);
		else if (which == 11) { /* the data patch: GDS (1), INT_SEL 4 (2), 33 bits on DATA_SEL 1 (3), 32 bits (0) */
			uint32_t *r = arg == 1 ? L12H_RM(&c, 0x28, 0, 5, 0, 0) :
				      arg == 2 ? L12H_RM(&c, 0x28, 0, 2, 0, 4) : L12H_RM(&c, 0x28, 0, 1, 0, 0);
			sceAgcQueueEndOfPipeActionPatchData(r, arg == 3 ? 0x100000000ull : 0xffffffffull);
		} else if (which == 12) /* the GCR patch on the WRITE_DATA (arg 1) or its own packet (0) */
			sceAgcQueueEndOfPipeActionPatchGcrCntl(arg ? wd : rm, 0x0a5);
		else if (which == 13)   /* the type patch on the wait frame (arg 1) or its own packet (0) */
			sceAgcQueueEndOfPipeActionPatchType(arg ? wt : rm, 0x14);
		else if (which == 14)   /* the data patch on the WRITE_DATA (arg 1) or its own packet (0) */
			sceAgcQueueEndOfPipeActionPatchData(arg ? wd : rm, 5);
		else if (which == 15)   /* the compare-function patch on the RELEASE_MEM (arg 1) or its own frame (0) */
			sceAgcWaitRegMemPatchCompareFunction(arg ? rm : wt, 5);
		else {                  /* a WRITE_DATA header with PREDICATE set (arg 1) or as written (0) */
			if (arg)
				wd[0] |= 1u;
			sceAgcWriteDataPatchSetCachePolicy(wd, 1);
		}
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* the words of p that differ from before, as a bit mask over the first n dwords */
static uint32_t l12h_changed(const uint32_t *p, const uint32_t *before, unsigned n)
{
	uint32_t m = 0;
	for (unsigned i = 0; i < n; i++)
		if (p[i] != before[i])
			m |= 1u << i;
	return m;
}

static void test_lot12h(void)
{
	struct cb c, d;
	static uint32_t m2[32];
	uint32_t *p, *q, before[16];

	/* WriteDataPatchSetDst: dw1 only; equal to the writer with that dst */
	cb_init(&c, g_mem, 64);
	p = L12H_WD(&c, 10, 0, 0x1000);
	memcpy(before, p, 6 * 4);
	expect("WRITE_DATA dst patch: answers 0", sceAgcWriteDataPatchSetDst(p, 5), 0);
	expect("WRITE_DATA dst patch: dw1 only", l12h_changed(p, before, 6), 2);
	cb_init(&d, m2, 32);
	q = L12H_WD(&d, 5, 0, 0x1000);
	expect("WRITE_DATA dst patch: the patched packet = the writer with dst 5 (PFP, TC_L2)", !memcmp(p, q, 24), 1);
	sceAgcWriteDataPatchSetDst(p, 4);
	expect("WRITE_DATA dst patch control: dst 4 (ME) is seen", !memcmp(p, q, 24), 0);
	sceAgcWriteDataPatchSetDst(p, 10);
	expect("WRITE_DATA dst patch: back to dst 10 gives the first packet", !memcmp(p, before, 24), 1);

	/* WriteDataPatchSetCachePolicy: dw1 [26:25] only */
	expect("WRITE_DATA policy patch: answers 0", sceAgcWriteDataPatchSetCachePolicy(p, 3), 0);
	expect("WRITE_DATA policy patch: dw1 only", l12h_changed(p, before, 6), 2);
	cb_init(&d, m2, 32);
	q = L12H_WD(&d, 10, 3, 0x1000);
	expect("WRITE_DATA policy patch: the patched packet = the writer with policy 3", !memcmp(p, q, 24), 1);
	sceAgcWriteDataPatchSetCachePolicy(p, 2);
	expect("WRITE_DATA policy patch control: policy 2 is seen", !memcmp(p, q, 24), 0);

	/* the Async forms on the Acb writer's packet: dst, policy, address */
	cb_init(&c, g_mem, 64);
	p = L12H_AWD(&c, 5, 0, 0x1000);
	memcpy(before, p, 6 * 4);
	expect("async WRITE_DATA dst patch: answers 0", sceAgcAsyncWriteDataPatchSetDst(p, 2), 0);
	expect("async WRITE_DATA dst patch: dw1 only", l12h_changed(p, before, 6), 2);
	cb_init(&d, m2, 32);
	q = L12H_AWD(&d, 2, 0, 0x1000);
	expect("async WRITE_DATA dst patch: the patched packet = the Acb writer with dst 2", !memcmp(p, q, 24), 1);
	sceAgcAsyncWriteDataPatchSetDst(p, 5);
	expect("async WRITE_DATA dst patch control: dst 5 is seen", !memcmp(p, q, 24), 0);
	expect("async WRITE_DATA policy patch: answers 0", sceAgcAsyncWriteDataPatchSetCachePolicy(p, 1), 0);
	expect("async WRITE_DATA address patch: answers 0",
	       sceAgcAsyncWriteDataPatchSetAddressOrOffset(p, 0x123400002000ull), 0);
	expect("async WRITE_DATA policy and address patches: dw1-3 only", l12h_changed(p, before, 6), 0xeu);
	cb_init(&d, m2, 32);
	q = L12H_AWD(&d, 5, 1, 0x123400002000ull);
	expect("async WRITE_DATA policy and address patches: = the Acb writer with them", !memcmp(p, q, 24), 1);
	sceAgcAsyncWriteDataPatchSetAddressOrOffset(p, 0x123400002004ull);
	expect("async WRITE_DATA address patch control: another address is seen", !memcmp(p, q, 24), 0);

	/* WaitRegMemPatchReference: the wait's dw4 only (cmd[8]); the 64-bit wait keeps the high half */
	cb_init(&c, g_mem, 64);
	p = L12H_WAIT(&c, 0, 3, 1);
	memcpy(before, p, 14 * 4);
	expect("wait reference patch: answers 0", sceAgcWaitRegMemPatchReference(p, 7), 0);
	expect("wait reference patch: the wait's dw4 only", l12h_changed(p, before, 14), 1u << 8);
	cb_init(&d, m2, 32);
	q = L12H_WAIT(&d, 0, 3, 7);
	expect("wait reference patch: the patched frame = the writer with reference 7", !memcmp(p, q, 56), 1);
	sceAgcWaitRegMemPatchReference(p, 8);
	expect("wait reference patch control: reference 8 is seen", !memcmp(p, q, 56), 0);
	cb_init(&c, g_mem, 64);
	p = L12H_WAIT(&c, 1, 3, 0x1122334400000001ull);
	memcpy(before, p, 16 * 4);
	sceAgcWaitRegMemPatchReference(p, 7);
	expect("64-bit wait reference patch: dw4 only, the high half (dw5) kept", l12h_changed(p, before, 16), 1u << 8);
	cb_init(&d, m2, 32);
	q = L12H_WAIT(&d, 1, 3, 0x1122334400000007ull);
	expect("64-bit wait reference patch: = the writer with the high half and 7", !memcmp(p, q, 64), 1);

	/* WaitRegMemPatchCompareFunction: the wait's dw1 [2:0] only (cmd[5]) */
	cb_init(&c, g_mem, 64);
	p = L12H_WAIT(&c, 0, 3, 1);
	memcpy(before, p, 14 * 4);
	expect("wait compare patch: answers 0", sceAgcWaitRegMemPatchCompareFunction(p, 5), 0);
	expect("wait compare patch: the wait's dw1 only", l12h_changed(p, before, 14), 1u << 5);
	cb_init(&d, m2, 32);
	q = L12H_WAIT(&d, 0, 5, 1);
	expect("wait compare patch: the patched frame = the writer with function 5", !memcmp(p, q, 56), 1);
	sceAgcWaitRegMemPatchCompareFunction(p, 4);
	expect("wait compare patch control: function 4 is seen", !memcmp(p, q, 56), 0);
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbWaitRegMem(&c, 1, 3, 0, A(0x1000), 1, ~0ull, 0x40);
	sceAgcWaitRegMemPatchCompareFunction(p, 0);
	cb_init(&d, m2, 32);
	q = sceAgcAcbWaitRegMem(&d, 1, 0, 0, A(0x1000), 1, ~0ull, 0x40);
	expect("wait compare patch: on the Acb frame = the Acb writer with function 0", !memcmp(p, q, 64), 1);

	/* QueueEndOfPipeActionPatchGcrCntl: dw1 [23:12] only */
	cb_init(&c, g_mem, 64);
	p = L12H_RM(&c, 0x28, 0, 2, 0x1111, 0);
	memcpy(before, p, 8 * 4);
	expect("EOP GCR patch: answers 0", sceAgcQueueEndOfPipeActionPatchGcrCntl(p, 0x2a5), 0);
	expect("EOP GCR patch: dw1 only", l12h_changed(p, before, 8), 2);
	cb_init(&d, m2, 32);
	q = L12H_RM(&d, 0x28, 0x2a5, 2, 0x1111, 0);
	expect("EOP GCR patch: the patched packet = the writer with GCR 0x2a5", !memcmp(p, q, 32), 1);
	sceAgcQueueEndOfPipeActionPatchGcrCntl(p, 0x2a4);
	expect("EOP GCR patch control: GCR 0x2a4 is seen", !memcmp(p, q, 32), 0);
	{                                       /* every GCR bit set, then cleared: all 12 bits replaced */
		struct cb e, f;
		static uint32_t m3[64], m4[32];
		cb_init(&e, m3, 64);
		uint32_t *r = L12H_RM(&e, 0x28, 0xfff, 2, 0x1111, 0);
		sceAgcQueueEndOfPipeActionPatchGcrCntl(r, 0);
		cb_init(&f, m4, 32);
		uint32_t *t = L12H_RM(&f, 0x28, 0, 2, 0x1111, 0);
		expect("EOP GCR patch: 0xfff patched to 0 = the writer with GCR 0", !memcmp(r, t, 32), 1);
	}

	/* QueueEndOfPipeActionPatchType: dw1 EVENT_TYPE and EVENT_INDEX only */
	expect("EOP type patch: answers 0", sceAgcQueueEndOfPipeActionPatchType(p, 0x2f), 0);
	cb_init(&d, m2, 32);
	q = L12H_RM(&d, 0x2f, 0x2a4, 2, 0x1111, 0);
	expect("EOP type patch: CS_DONE = the writer with it (EVENT_INDEX 6)", !memcmp(p, q, 32), 1);
	sceAgcQueueEndOfPipeActionPatchType(p, 0x14);
	cb_init(&d, m2, 32);
	q = L12H_RM(&d, 0x14, 0x2a4, 2, 0x1111, 0);
	expect("EOP type patch: 0x14 = the writer with it (EVENT_INDEX 5)", !memcmp(p, q, 32), 1);
	sceAgcQueueEndOfPipeActionPatchType(p, 0x30);
	expect("EOP type patch control: PS_DONE is seen", !memcmp(p, q, 32), 0);
	expect("EOP type and GCR patches: dw1 only", l12h_changed(p, before, 8), 2);

	/* QueueEndOfPipeActionPatchData: dw5-6 only */
	cb_init(&c, g_mem, 64);
	p = L12H_RM(&c, 0x28, 0, 2, 0x1111, 0);
	memcpy(before, p, 8 * 4);
	expect("EOP data patch: answers 0", sceAgcQueueEndOfPipeActionPatchData(p, 0x1122334455667788ull), 0);
	expect("EOP data patch: dw5-6 only", l12h_changed(p, before, 8), 0x60u);
	cb_init(&d, m2, 32);
	q = L12H_RM(&d, 0x28, 0, 2, 0x1122334455667788ull, 0);
	expect("EOP data patch: the patched packet = the writer with that data", !memcmp(p, q, 32), 1);
	sceAgcQueueEndOfPipeActionPatchData(p, 0x1122334455667789ull);
	expect("EOP data patch control: other data is seen", !memcmp(p, q, 32), 0);
	cb_init(&c, g_mem, 64);
	p = L12H_RM(&c, 0x28, 0, 1, 0, 0);
	sceAgcQueueEndOfPipeActionPatchData(p, 0xdeadbeefu);
	cb_init(&d, m2, 32);
	q = L12H_RM(&d, 0x28, 0, 1, 0xdeadbeefu, 0);
	expect("EOP data patch: a 32-bit release = the writer with that data", !memcmp(p, q, 32), 1);

	/* stops, each with a control that does not stop */
	expect("WRITE_DATA dst patch: the RELEASE_MEM stops", lot12h_stops(0, 1), 7);
	expect("WRITE_DATA dst patch control: its own packet does not stop", lot12h_stops(0, 0), 0);
	expect("WRITE_DATA dst patch: dst 0x20 (past 5 bits) stops", lot12h_stops(1, 0x20), 7);
	expect("WRITE_DATA dst patch: dst 6 (DST_SEL 3) stops", lot12h_stops(1, 6), 7);
	expect("WRITE_DATA dst patch control: dst 11 (DST_SEL 5, PFP) does not stop", lot12h_stops(1, 11), 0);
	expect("WRITE_DATA dst patch: dw1 bit 31 set stops", lot12h_stops(2, 1), 7);
	expect("WRITE_DATA dst patch control: dw1 bit 31 clear does not stop", lot12h_stops(2, 0), 0);
	expect("async WRITE_DATA dst patch: dst 3 stops", lot12h_stops(3, 3), 7);
	expect("async WRITE_DATA dst patch: dst 0x12 stops", lot12h_stops(3, 0x12), 7);
	expect("async WRITE_DATA dst patch control: dst 2 does not stop", lot12h_stops(3, 2), 0);
	expect("WRITE_DATA policy patch: policy 4 stops", lot12h_stops(4, 4), 7);
	expect("WRITE_DATA policy patch control: policy 3 does not stop", lot12h_stops(4, 3), 0);
	expect("async WRITE_DATA policy patch: the wait frame stops", lot12h_stops(5, 1), 7);
	expect("async WRITE_DATA policy patch control: the Acb WRITE_DATA does not stop", lot12h_stops(5, 0), 0);
	expect("async WRITE_DATA address patch: an unaligned address stops", lot12h_stops(6, 0x1002), 7);
	expect("async WRITE_DATA address patch control: an aligned one does not stop", lot12h_stops(6, 0x1004), 0);
	expect("wait reference patch: the WRITE_DATA stops", lot12h_stops(7, 1), 7);
	expect("wait reference patch: a frame with tag header 0xc0027901 stops", lot12h_stops(7, 2), 7);
	expect("wait reference patch control: its own frame does not stop", lot12h_stops(7, 0), 0);
	expect("wait compare patch: function 7 (reserved) stops", lot12h_stops(8, 7), 7);
	expect("wait compare patch control: function 6 does not stop", lot12h_stops(8, 6), 0);
	expect("EOP GCR patch: 0x1000 (past 12 bits) stops", lot12h_stops(9, 0x1000), 7);
	expect("EOP GCR patch: GL2_INV without GL2_WB (0x100) stops", lot12h_stops(9, 0x100), 7);
	expect("EOP GCR patch: 0x5a5 (GL2_INV without GL2_WB) stops", lot12h_stops(9, 0x5a5), 7);
	expect("EOP GCR patch control: GL2_INV with GL2_WB (0x300) does not stop", lot12h_stops(9, 0x300), 0);
	expect("EOP type patch: 0x31 stops", lot12h_stops(10, 0x31), 7);
	expect("EOP type patch: 0x40 stops", lot12h_stops(10, 0x40), 7);
	expect("EOP type patch control: 0x30 does not stop", lot12h_stops(10, 0x30), 0);
	expect("EOP data patch: a GDS release stops", lot12h_stops(11, 1), 7);
	expect("EOP data patch: an INT_SEL 4 release stops", lot12h_stops(11, 2), 7);
	expect("EOP data patch: 33 bits on a 32-bit release stops", lot12h_stops(11, 3), 7);
	expect("EOP data patch control: 32 bits on a 32-bit release does not stop", lot12h_stops(11, 0), 0);
	expect("EOP GCR patch: the WRITE_DATA stops", lot12h_stops(12, 1), 7);
	expect("EOP GCR patch control: its own packet does not stop", lot12h_stops(12, 0), 0);
	expect("EOP type patch: the wait frame stops", lot12h_stops(13, 1), 7);
	expect("EOP type patch control: its own packet does not stop", lot12h_stops(13, 0), 0);
	expect("EOP data patch: the WRITE_DATA stops", lot12h_stops(14, 1), 7);
	expect("EOP data patch control: its own packet does not stop", lot12h_stops(14, 0), 0);
	expect("wait compare patch: the RELEASE_MEM stops", lot12h_stops(15, 1), 7);
	expect("wait compare patch control: its own frame does not stop", lot12h_stops(15, 0), 0);
	expect("WRITE_DATA policy patch: a header with PREDICATE set stops", lot12h_stops(16, 1), 7);
	expect("WRITE_DATA policy patch control: the header as written does not stop", lot12h_stops(16, 0), 0);
}

/*
 * 28. A title's compute packets in the graphics ring's form (sdk/PROPOSAL-compute-queue/amendment-1.md amendment 1,
 * Concretely 2, rule 5). On gfx1013 RADV runs every compute job on the graphics ring (its only queue
 * family with compute, tests/perf/radv_ref/cqgfx_run.txt); tools/radv_draw_ref --compute-on-gfx recorded
 * there the jobs an Acb writes (tests/perf/radv_ref/cqgfx_*.hex). For each packet Ariel's Acb* writers
 * (and the Cb* / Dcb* ones an Acb shares) emit, the fields that pick an engine or a shader type
 * must hold a value RADV itself writes on that ring:
 *   - the header's SHADER_TYPE (bit 1, mesa sid.h PKT3_SHADER_TYPE_S), every opcode;
 *   - WRITE_DATA dw1 ENGINE_SEL [31:30] (0 ME, 1 PFP), COPY_DATA dw1 ENGINE_SEL [31:30],
 *     WAIT_REG_MEM dw1 ENGINE_SEL [9:8] (0 ME, 1 PFP), DMA_DATA dw1 ENGINE_SEL [0] (0 ME, 1 PFP),
 *     ACQUIRE_MEM dw1 ENGINE_SEL [31] (0 PFP, 1 ME): mesa 26.2.6 build/src/amd/common/
 *     amd_cp_packets_gfx11.h S_371 / S_401 / S_3C1 / S_501 / S_581A_ENGINE_SEL (GFX10 has the same
 *     forms on these packets: ac_cmdbuf_cp.c ac_emit_cp_acquire_mem takes the GFX10+ branch).
 * An opcode RADV does not write on that ring at all counts as a difference too. Expected, with their
 * reason: DISPATCH_DIRECT and DISPATCH_INDIRECT without SHADER_TYPE, the console's own headers
 * (0xc0031500, 0xc0011600;
 * research/libSceAgc-spec/packet-writers.md), which ran title A's compute shaders right on the graphics ring
 * (docs/BOARD-FACTS/hardware-ngg-cp-shaders.md, 20261107-215103-part2). Controls: the Acb's ACQUIRE_MEM with ENGINE_SEL = ME
 * is one difference, its WAIT_REG_MEM on the PFP one, and with no expected list the two dispatches
 * are two.
 */
struct eng_field { unsigned op, dw; uint32_t mask; };
static const struct eng_field k_eng[] = {
	{ 0x37, 1, 0xc0000000u }, { 0x40, 1, 0xc0000000u }, { 0x3c, 1, 0x300u }, { 0x50, 1, 0x1u },
	{ 0x58, 1, 0x80000000u },
};
#define ENG_OPS 256
#define ENG_SEEN 8
static unsigned g_ref_n[ENG_OPS];                       /* per opcode: the (shader type, field) pairs seen */
static uint64_t g_ref_v[ENG_OPS][ENG_SEEN];

static uint64_t eng_key(const uint32_t *p, unsigned n)
{
	unsigned op = (p[0] >> 8) & 0xffu;
	uint64_t key = (uint64_t)((p[0] >> 1) & 1u) << 32;
	for (unsigned k = 0; k < sizeof k_eng / sizeof k_eng[0]; k++)
		if (k_eng[k].op == op && k_eng[k].dw < n)
			key |= p[k_eng[k].dw] & k_eng[k].mask;
	return key;
}

/* the reference: every packet of RADV's two IBs; -1 when a file is missing or does not walk */
static int eng_load(const char *path)
{
	FILE *f = fopen(path, "r");
	if (!f)
		return -1;
	static uint32_t w[4096];
	unsigned n = 0;
	unsigned x;
	while (n < 4096 && fscanf(f, "%x", &x) == 1)
		w[n++] = x;
	fclose(f);
	for (unsigned i = 0; i < n;) {
		if (w[i] >> 30 != 3u)
			return -1;
		unsigned len = ((w[i] >> 16) & 0x3fffu) + 2u, op = (w[i] >> 8) & 0xffu;
		if (i + len > n)
			return -1;
		uint64_t key = eng_key(w + i, len);
		bool have = false;
		for (unsigned k = 0; k < g_ref_n[op]; k++)
			have |= g_ref_v[op][k] == key;
		if (!have && g_ref_n[op] < ENG_SEEN)
			g_ref_v[op][g_ref_n[op]++] = key;
		i += len;
	}
	return (int)n;
}

/* the expected differences: (opcode, key) */
static const struct { unsigned op; uint64_t key; } k_eng_expected[] = {
	{ 0x15, 0 },    /* DISPATCH_DIRECT, the console's header: no SHADER_TYPE */
	{ 0x16, 0 },    /* DISPATCH_INDIRECT, the same */
};

/* the packets of [p, p + n): how many hold a shader type or engine value RADV does not write, the
 * expected ones left out when `expected` */
static unsigned eng_diff(const uint32_t *p, unsigned n, bool print, bool expected)
{
	unsigned diff = 0;
	for (unsigned i = 0; i < n;) {
		unsigned len = ((p[i] >> 16) & 0x3fffu) + 2u, op = (p[i] >> 8) & 0xffu;
		uint64_t key = eng_key(p + i, len);
		bool have = false;
		for (unsigned k = 0; k < g_ref_n[op]; k++)
			have |= g_ref_v[op][k] == key;
		for (unsigned k = 0; expected && k < sizeof k_eng_expected / sizeof k_eng_expected[0]; k++)
			have |= k_eng_expected[k].op == op && k_eng_expected[k].key == key;
		if (!have) {
			diff++;
			if (print)
				printf("[agc_cb] engine: opcode %#x at dword %u, shader type %u, field %#x: %s\n", op, i,
				       (unsigned)(key >> 32), (unsigned)key,
				       g_ref_n[op] ? "not a value RADV writes on the graphics ring" : "RADV writes no such packet there");
		}
		i += len;
	}
	return diff;
}

uint32_t *sceAgcAcbCopyData(struct cb *buf, uint8_t dst, uint8_t dcp, uint64_t daddr, uint8_t src, uint8_t scp,
			    uint64_t saddr, uint8_t item, uint8_t wc);

static unsigned eng_acb(uint32_t *mem, unsigned cap, int control)
{
	static uint64_t lab[8];
	const uint64_t a = (uint64_t)(uintptr_t)lab;
	static const uint32_t one = 1, sh[2] = { 0, 0 };
	struct cb c;
	cb_init(&c, mem, cap);
	sceAgcAcbWriteData(&c, 5, 0, a, &one, 1, 0, 1);
	sceAgcAcbCopyData(&c, 2, 3, a + 8, 9, 3, 0, 1, 0);              /* title C's GPU clock copy */
	sceAgcAcbDmaData(&c, 0, 0, a + 16, 0, 0, a, 16, 0, 0);
	uint32_t *w = sceAgcAcbWaitRegMem(&c, 0, 3, 0, lab, 1, 0xffffffffu, 400);
	if (control == 2)
		w[5] |= 1u << 8;                                        /* the wait after the tag: ENGINE_SEL PFP */
	uint32_t *acq = sceAgcAcbAcquireMem(&c, 0x300, lab, 64, 400);
	if (control == 1)
		acq[1] |= 1u << 31;                                     /* ENGINE_SEL = ME */
	sceAgcAcbEventWrite(&c, 7, NULL);                               /* CS_PARTIAL_FLUSH */
	sceAgcCbReleaseMem(&c, 0x28, 0, 1, 0, lab + 4, 1, 1, 0, 1, 0, 0);
	sceAgcCbSetShRegisterRangeDirect(&c, 0x20c, sh, 2);
	sceAgcCbDispatch(&c, 4, 2, 1, 1);
	sceAgcDcbSetBaseIndirectArgs(&c, 1, lab);
	sceAgcDcbDispatchIndirect(&c, 0, 0);
	return (unsigned)(c.cursor_up - mem);
}

static void test_engine_forms(void)
{
	int pre = eng_load("../tests/perf/radv_ref/cqgfx_preamble.hex"), main_ = eng_load("../tests/perf/radv_ref/cqgfx_main.hex");
	expect("engine forms: RADV's two IBs on the graphics ring read (176 + 184 dwords)", pre + main_, 360);
	static uint32_t mem[256];
	unsigned n = eng_acb(mem, 256, 0);
	expect("engine forms: every Acb packet's shader type and engine are values RADV writes there, the two "
	       "expected dispatch headers aside", eng_diff(mem, n, true, true), 0);
	expect("engine forms control: with no expected list the two dispatch headers differ", eng_diff(mem, n, false, false),
	       2);
	n = eng_acb(mem, 256, 1);
	expect("engine forms control: ACQUIRE_MEM with ENGINE_SEL = ME is one difference", eng_diff(mem, n, false, true), 1);
	n = eng_acb(mem, 256, 2);
	expect("engine forms control: WAIT_REG_MEM on the PFP is one difference", eng_diff(mem, n, false, true), 1);
}

/* class A, step 1: the Acb markers and flow writers (research/libSceAgc-spec/class-a.md, "Class A, step 1") */
uint32_t *sceAgcAcbPushMarker(struct cb *buf, const char *str, uint32_t color);
uint32_t *sceAgcAcbPopMarker(struct cb *buf);
uint32_t *sceAgcAcbPushMarkerSpan(struct cb *buf, const char *str, uint32_t length, uint32_t color);
uint32_t *sceAgcAcbSetMarker(struct cb *buf, const char *str, uint32_t color);
uint32_t *sceAgcAcbSetMarkerSpan(struct cb *buf, const char *str, uint32_t length, uint32_t color);
uint32_t *sceAgcAcbResetQueue(struct cb *buf, uint32_t op, uint32_t state);
uint32_t *sceAgcAcbJump(struct cb *buf, uint8_t cachePolicy, const uint32_t *target, uint32_t n);
uint32_t *sceAgcAcbCondExec(struct cb *buf, const volatile uint32_t *address, uint32_t n);
uint32_t *sceAgcAcbDispatchIndirect(struct cb *buf, const volatile void *args, uint32_t modifier);
uint32_t *sceAgcAcbRewind(struct cb *buf, uint32_t initialState);
#define U32V(x) ((const volatile uint32_t *)(uintptr_t)(x))

/* which: 0 PushMarkerSpan(arg ? text : NULL, arg), 1 the same through SetMarkerSpan, 2 ResetQueue(arg,
 * 0); the exit status */
static int class_a1_stops(int which, uint32_t arg)
{
	static uint32_t mem[0x4100];
	static char text[0x10000];
	struct cb c;
	cb_init(&c, mem, 0x4100);
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		freopen("/dev/null", "w", stdout);
		if (which == 0)
			sceAgcAcbPushMarkerSpan(&c, arg > 1u ? text : NULL, arg, 0);
		else if (which == 1)
			sceAgcAcbSetMarkerSpan(&c, arg > 1u ? text : NULL, arg, 0);
		else
			sceAgcAcbResetQueue(&c, arg, 0);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void test_class_a1(void)
{
	struct cb c;
	uint32_t *p;
	/* the Acb pop and the Dcb pop differ in RESET_FILTER_CAM only (the control: the Dcb form's header) */
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbPopMarker(&c);
	expect("class A1 control: the Dcb pop's header has RESET_FILTER_CAM", p[0], 0xc0017904u);

	/* the push: the Dcb form's NOP with the text, NUL-terminated and padded */
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbPushMarker(&c, "Sync", 0x12345678u);
	expect("class A1: AcbPushMarker(\"Sync\") is a 3-dword NOP, the text, then a zero dword",
	       p[0] == 0xc0011000u && !memcmp(p + 1, "Sync", 4) && p[2] == 0 && c.cursor_up == g_mem + 3, 1);
	{
		struct cb d;
		static uint32_t m2[16];
		cb_init(&d, m2, 16);
		sceAgcDcbPushMarker(&d, "Sync", 0);
		expect("class A1: the Acb push = the Dcb push", !memcmp(g_mem, m2, 12), 1);
	}

	/* the span: `length` bytes, not the string's end */
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbPushMarkerSpan(&c, "abcdef", 3, 0);
	expect("class A1: PushMarkerSpan(\"abcdef\", 3) holds \"abc\" and a NUL in one dword",
	       p[0] == 0xc0001000u && p[1] == 0x00636261u && c.cursor_up == g_mem + 2, 1);
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbPushMarkerSpan(&c, NULL, 0, 0);
	expect("class A1: an empty span is a NOP of one zero dword", p[0] == 0xc0001000u && p[1] == 0, 1);

	/* SetMarker / SetMarkerSpan: the push, then the Acb pop; the push returned */
	uint32_t pop[3];
	cb_init(&c, pop, 3);
	sceAgcAcbPopMarker(&c);
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbSetMarker(&c, "Sync", 0);
	expect("class A1: SetMarker = the push (returned) then the Acb pop",
	       p == g_mem && p[0] == 0xc0011000u && !memcmp(p + 3, pop, sizeof pop) &&
		       c.cursor_up == g_mem + 6, 1);
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbSetMarkerSpan(&c, "abcdef", 3, 0);
	expect("class A1: SetMarkerSpan = the span push then the Acb pop",
	       p == g_mem && p[1] == 0x00636261u && p[2] == 0xc0017900u && c.cursor_up == g_mem + 5, 1);

	/* REWIND: the Dcb form's words */
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbRewind(&c, 3);
	expect("class A1: AcbRewind(3) = REWIND with VALID", p[0] == 0xc0005900u && p[1] == 0x80000000u, 1);
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbRewind(&c, 0);
	expect("class A1 control: AcbRewind(0) leaves VALID clear", p[1], 0);

	/* each writer moves the cursor by its GetSize */
	expect("class A1: AcbJump moves by AcbJumpGetSize", MOVED(sceAgcAcbJump(&c, 0, JT(0x1000), 4)),
	       sceAgcAcbJumpGetSize());
	expect("class A1: AcbCondExec moves by AcbCondExecGetSize", MOVED(sceAgcAcbCondExec(&c, U32V(0x1000), 4)),
	       sceAgcAcbCondExecGetSize());
	expect("class A1: AcbDispatchIndirect moves by its GetSize", MOVED(sceAgcAcbDispatchIndirect(&c, A(0x1000), 1)),
	       sceAgcAcbDispatchIndirectGetSize());
	expect("class A1: AcbRewind moves by AcbRewindGetSize", MOVED(sceAgcAcbRewind(&c, 1)), sceAgcAcbRewindGetSize());

	/* stops, each with a control that does not stop */
	expect("class A1: a null span text with a length stops", class_a1_stops(0, 1), 7);
	expect("class A1 control: a null span text of length 0 does not stop", class_a1_stops(0, 0), 0);
	expect("class A1: a span of 0xfff0 bytes stops", class_a1_stops(0, 0xfff0u), 7);
	expect("class A1 control: a span of 0xffee bytes does not stop", class_a1_stops(0, 0xffeeu), 0);
	expect("class A1: SetMarkerSpan of 0xfff0 bytes stops", class_a1_stops(1, 0xfff0u), 7);
	expect("class A1: AcbResetQueue op 0x1000 stops", class_a1_stops(2, 0x1000u), 7);
	expect("class A1 control: AcbResetQueue op 0xfff does not stop", class_a1_stops(2, 0xfffu), 0);
}

/* class A, step 2: the Acb atomic and semaphore writers (research/libSceAgc-spec/class-a.md, "Class A, step 2") */
uint32_t *sceAgcAcbAtomicMem(struct cb *buf, uint8_t atomicOp, uint8_t command, const volatile void *address,
			     uint32_t cachePolicy, uint64_t srcData, uint64_t compareData, uint16_t loopInterval);
uint32_t *sceAgcAcbMemSemaphore(struct cb *buf, const volatile void *address, uint8_t waitForMailbox,
				uint8_t signalType, uint8_t operation);

static void test_class_a2(void)
{
	struct cb c;
	uint32_t *p;
	/* one field at a time: mesa's cache_policy [26:25], the compare data, loop_interval [12:0] */
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbAtomicMem(&c, 0x48, 1, A(0x2000), 7, 1, 0x1122334455667788ull, 0xffff);
	expect("class A2: AtomicMem cachePolicy 7 -> cache_policy 3, op 0x48, command 1", p[1], 0x06000148u);
	expect("class A2: AtomicMem compare data over dwords 6-7, loop interval kept to 13 bits",
	       p[6] == 0x55667788u && p[7] == 0x11223344u && p[8] == 0x1fffu, 1);
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbAtomicMem(&c, 0xff, 0xff, A(0x2000), 0, 0, 0, 0);
	expect("class A2 control: atomicOp 0xff and command 0xff stay in their fields", p[1], 0xf7fu);

	/* SEM_USE_MAILBOX [16] (nvd.h): the low bit of waitForMailbox */
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbMemSemaphore(&c, A(0x2000), 1, 0, 7);
	expect("class A2: MemSemaphore wait with the mailbox -> SEM_SEL 7, USE_MAILBOX", p[7], 0xe0010000u);
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbMemSemaphore(&c, A(0x2000), 2, 0, 6);
	expect("class A2 control: waitForMailbox 2 leaves USE_MAILBOX clear (signal, SEM_SEL 6)", p[7],
	       0xc0000000u);

	expect("class A2: AcbAtomicMem moves by AcbAtomicMemGetSize",
	       MOVED(sceAgcAcbAtomicMem(&c, 0, 0, A(0x1000), 0, 0, 0, 0)), sceAgcAcbAtomicMemGetSize());
	expect("class A2: AcbMemSemaphore moves 32 bytes (a 4-dword tag, a 4-dword MEM_SEMAPHORE)",
	       MOVED(sceAgcAcbMemSemaphore(&c, A(0x1000), 0, 0, 6)), 32);
}

/* class A, step 3: the Acb flip, rendering wait and workload markers (research/libSceAgc-spec/class-a.md,
 * "Class A, step 3") */
uint32_t *sceAgcAcbSetFlip(struct cb *buf, uint32_t videoOutHandle, int32_t displayBufferIndex, uint32_t flipMode,
			   int64_t flipArg);
uint32_t *sceAgcAcbWaitUntilSafeForRendering(struct cb *buf, uint32_t handle, uint32_t index);
uint32_t *sceAgcAcbSetWorkloadsActive(struct cb *buf, uint32_t streamId, const uint32_t *ids, uint32_t count);
uint32_t *sceAgcAcbSetWorkloadComplete(struct cb *buf, uint32_t streamId, uint32_t workloadId);
uint32_t *sceAgcAcbSetWorkloadStreamInactive(struct cb *buf, uint32_t streamId);

/* the streams the test registers (agc_driver.c keeps the real set) */
static uint32_t g_test_streams;
bool ariel_agc_workload_stream_registered(uint32_t id)
{
	return id >= 1u && id <= 31u && (g_test_streams >> id & 1u);
}

/* this test's streams and workloads; 64 is the first id and the first count past the 64-bit mask */
#define WL_STREAM 6
#define WL_STREAM_B 19
static const uint32_t g_wl_one[] = { 9 }, g_wl_dup[] = { 7, 20, 7 }, g_wl_big[] = { 12, 64 };
static uint32_t g_wl_all[64];

/* a null answer with nothing written and the cursor where it was */
static int wl_null(uint32_t *(*call)(struct cb *, int), int arg)
{
	struct cb c;
	cb_init(&c, g_mem, 64);
	for (unsigned i = 0; i < 64; i++)
		g_mem[i] = 0xdeadbeefu;
	uint32_t *p = call(&c, arg);
	int clean = 1;
	for (unsigned i = 0; i < 64; i++)
		clean &= g_mem[i] == 0xdeadbeefu;
	return p == NULL && c.cursor_up == g_mem && clean;
}
static uint32_t *wl_active_case(struct cb *c, int k)
{
	static const struct { const uint32_t *ids; uint32_t n; } t[] = {
		{ g_wl_one, 1 }, { g_wl_dup, 3 }, { g_wl_big, 2 }, { g_wl_one, 0 }, { g_wl_all, 64 }, { NULL, 1 },
	};
	return sceAgcAcbSetWorkloadsActive(c, (uint32_t)k >> 8, t[k & 0xff].ids, t[k & 0xff].n);
}
static uint32_t *wl_complete_case(struct cb *c, int k)
{
	return sceAgcAcbSetWorkloadComplete(c, (uint32_t)k >> 8, (uint32_t)k & 0xffu);
}
static uint32_t *wl_inactive_case(struct cb *c, int k) { return sceAgcAcbSetWorkloadStreamInactive(c, (uint32_t)k); }

/* 7 when the call stops the run (ariel_stop), 0 when it returns */
static int class_a3_stops(int which, uint32_t arg)
{
	static uint32_t mem[64];
	struct cb c;
	cb_init(&c, mem, 64);
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		freopen("/dev/null", "w", stdout);
		if (which == 0)
			sceAgcAcbSetFlip(&c, 1, 0, arg, 0);
		else if (which == 1)
			sceAgcAcbWaitUntilSafeForRendering(&c, 1, arg);
		else
			sceAgcAcbSetWorkloadStreamInactive(arg ? NULL : &c, WL_STREAM);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void test_class_a3(void)
{
	struct cb c;
	uint32_t *p;
	for (unsigned i = 0; i < 64; i++)
		g_wl_all[i] = i;

	/* not registered: null, nothing written (research/libSceAgc-spec/class-a.md) */
	g_test_streams = 0;
	expect("class A3: active on a stream not registered answers null, writes nothing",
	       wl_null(wl_active_case, WL_STREAM << 8), 1);
	expect("class A3: ... with a null list (the stream is checked first)", wl_null(wl_active_case, WL_STREAM << 8 | 5), 1);
	expect("class A3: complete on a stream not registered answers null", wl_null(wl_complete_case, WL_STREAM << 8 | 5), 1);
	expect("class A3: inactive on a stream not registered answers null", wl_null(wl_inactive_case, WL_STREAM), 1);
	expect("class A3: stream 32, past the last, answers null", wl_null(wl_inactive_case, 32), 1);

	g_test_streams = 1u << WL_STREAM | 1u << WL_STREAM_B;
	expect("class A3 control: active on the registered stream does not answer null",
	       wl_null(wl_active_case, WL_STREAM << 8), 0);
	/* registered, the measured nulls: an id twice, an id of 64, a count of 0 or 64, a null list,
	 * complete with id 64 */
	expect("class A3: active with an id twice answers null", wl_null(wl_active_case, WL_STREAM << 8 | 1), 1);
	expect("class A3: active with id 64 answers null", wl_null(wl_active_case, WL_STREAM << 8 | 2), 1);
	expect("class A3: active with a count of 0 answers null", wl_null(wl_active_case, WL_STREAM << 8 | 3), 1);
	expect("class A3: active with a count of 64 answers null", wl_null(wl_active_case, WL_STREAM << 8 | 4), 1);
	expect("class A3: active with a null list answers null", wl_null(wl_active_case, WL_STREAM << 8 | 5), 1);
	expect("class A3: complete with id 64 answers null", wl_null(wl_complete_case, WL_STREAM << 8 | 64), 1);
	expect("class A3 control: complete with id 63 does not", wl_null(wl_complete_case, WL_STREAM << 8 | 63), 0);
	expect("class A3: a stream unregistered again answers null", (g_test_streams = 1u << WL_STREAM_B,
	       wl_null(wl_inactive_case, WL_STREAM)), 1);
	g_test_streams = 1u << WL_STREAM;
	expect("class A3: a null buffer with a registered stream stops (the console faults)", class_a3_stops(2, 1), 7);
	expect("class A3 control: the same call with a buffer does not stop", class_a3_stops(2, 0), 0);

	expect("class A3: AcbSetWorkloadsActive moves 72 bytes (18 dwords)",
	       MOVED(sceAgcAcbSetWorkloadsActive(&c, WL_STREAM, g_wl_one, 1)), 72);
	expect("class A3: AcbSetWorkloadComplete moves 48 bytes (12 dwords)",
	       MOVED(sceAgcAcbSetWorkloadComplete(&c, WL_STREAM, 9)), 48);
	expect("class A3: AcbSetWorkloadStreamInactive moves 36 bytes (9 dwords)",
	       MOVED(sceAgcAcbSetWorkloadStreamInactive(&c, WL_STREAM)), 36);

	/* flip and rendering wait: null for a port that is not open, and for the open port the Dcb forms'
	 * words */
	cb_init(&c, g_mem, 64);
	expect("class A3: AcbSetFlip on a port not open answers null, writes nothing",
	       sceAgcAcbSetFlip(&c, 7, 2, 4, 9) == NULL && c.cursor_up == g_mem,
	       1);
	expect("class A3: AcbWaitUntilSafeForRendering on a port not open answers null",
	       sceAgcAcbWaitUntilSafeForRendering(&c, 2, 3) == NULL && c.cursor_up == g_mem, 1);
	uint32_t acb[7], dcb[7];
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbSetFlip(&c, 1, 2, 4, (int64_t)0x8000000000000007ull);
	memcpy(acb, p, sizeof acb);
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbSetFlip(&c, 1, 2, 4, (int64_t)0x8000000000000007ull);
	memcpy(dcb, p, sizeof dcb);
	expect("class A3: AcbSetFlip writes the Dcb form's 7 words", memcmp(acb, dcb, sizeof acb), 0);
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbSetFlip(&c, 1, 3, 4, (int64_t)0x8000000000000007ull);
	expect("class A3 control: another index changes the Dcb words compared", memcmp(acb, p, sizeof acb) != 0, 1);
	cb_init(&c, g_mem, 64);
	p = sceAgcAcbWaitUntilSafeForRendering(&c, 1, 2);
	memcpy(acb, p, 16);
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbWaitUntilSafeForRendering(&c, 1, 2);
	expect("class A3: AcbWaitUntilSafeForRendering writes the Dcb form's 4 words", memcmp(acb, p, 16), 0);
	expect("class A3: AcbSetFlip mode 7 stops", class_a3_stops(0, 7), 7);
	expect("class A3 control: AcbSetFlip mode 6 does not stop", class_a3_stops(0, 6), 0);
	expect("class A3: AcbWaitUntilSafeForRendering index 16 stops", class_a3_stops(1, 16), 7);
	expect("class A3 control: index 15 does not stop", class_a3_stops(1, 15), 0);
}

/*
 * One packet per writer against words built here from published definitions, with arguments of this
 * test's that set the bits a field must drop:
 *   - opcodes: mesa 26.2.6 src/amd/common/sid.h PKT3_* (0x64: src/amd/packets/pm4_it_opcodes_gfx11.h);
 *   - dword order and field positions: mesa src/amd/packets/cp_pm4_table_data_gfx11.json (mesa has no
 *     GFX10 table); RELEASE_MEM's 12-bit GCR_CNTL and MEM_SEMAPHORE: linux
 *     drivers/gpu/drm/amd/amdgpu/nvd.h; register fields: mesa src/amd/registers/gfx10.json;
 *   - which argument goes to which field, and the constants no public header explains (the draw
 *     location 0x280 for "none", the jump's PRE_ENA and VMID, 0x80 in the multi-instanced draw, the
 *     cbDbOp mask): the contract in research/libSceAgc-spec/;
 *   - the workload markers' tags, table address, atomic command and policies: facts from the gist that
 *     research/libSceAgc-spec/class-a.md cites (its data is not here); the packets, the fields and the
 *     two atomic operations: mesa.
 * ANY: a word this test cannot judge from such a source (the values of the thread-trace tags). It is
 * not compared, and each use is named at the end of test_own_packets.
 */
#define ANY (1ull << 32)
#define H(op, dwords) (3u << 30 | (uint32_t)((dwords) - 2) << 16 | (uint32_t)(op) << 8)
#define F(v, lo, bits) (((uint32_t)(v) & ((1u << (bits)) - 1u)) << (lo))
#define LO(a) ((uint32_t)(a))
#define HI(a) ((uint32_t)((uint64_t)(a) >> 32))
#define CAM 4u                                  /* sid.h PKT3_RESET_FILTER_CAM_S */
#define USERDATA_2 ((0x30d08u - 0x30000u) / 4)  /* gfx10.json SQ_THREAD_TRACE_USERDATA_2, uconfig space */
#define USER_DATA_GS_0 ((0xb230u - 0xb000u) / 4) /* gfx10.json SPI_SHADER_USER_DATA_GS_0, SH space */
#define USER_DATA_HS_0 ((0xb430u - 0xb000u) / 4) /* gfx10.json SPI_SHADER_USER_DATA_HS_0 */
#define NOT_EOP (1u << 5)                       /* gfx10.json VGT_DRAW_INITIATOR */
#define AUTO_INDEX 2u                           /* gfx10.json VGT_DRAW_INITIATOR SOURCE_SELECT */
/* gfx10.json COMPUTE_DISPATCH_INITIATOR: COMPUTE_SHADER_EN, ORDER_MODE; then the modifier's five */
#define INIT_FIXED (1u | 1u << 6)
#define INIT_ALL (INIT_FIXED | 1u << 3 | 1u << 4 | 1u << 5 | 1u << 13 | 1u << 15)
#define AD 0x2a5b3c6d9effull                    /* an address with every low bit set, never mapped */
#define AD2 0x1c4e8f70a2b4ull                   /* a dword-aligned one */

/* how many words of the packet at p differ, plus one when the answer or the cursor is wrong */
static int own_diff(const char *name, const uint32_t *p, const struct cb *c, const uint64_t *want, unsigned n,
		    bool print)
{
	int miss = 0;
	if (p != g_mem || c->cursor_up != g_mem + n) {
		if (print)
			printf("[agc_cb] %s: not the packet's address, or the cursor did not move %u\n", name, n);
		miss++;
	}
	for (unsigned i = 0; i < n; i++) {
		if (want[i] & ANY || g_mem[i] == (uint32_t)want[i])
			continue;
		if (print)
			printf("[agc_cb] %s: dword %u is %#x, want %#x\n", name, i, g_mem[i], (uint32_t)want[i]);
		miss++;
	}
	return miss;
}
#define OWN(name, call, ...)                                                                           \
	do {                                                                                           \
		const uint64_t w_[] = { __VA_ARGS__ };                                                 \
		cb_init(&c, g_mem, 64);                                                                \
		p = call;                                                                              \
		expect("packet: " name, own_diff(name, p, &c, w_, sizeof w_ / sizeof w_[0], true), 0); \
	} while (0)

static void test_own_packets(void)
{
	struct cb c;
	uint32_t *p;
	const uint32_t n1 = 0x13579bdfu, n2 = 0x2468ace1u;
	const uint64_t q1 = 0x1122334455667788ull, q2 = 0x99aabbccddeeff01ull;

	/* fences and caches */
	OWN("CbReleaseMem", sceAgcCbReleaseMem(&c, 0x2f, 0xffff, 0xfe, 0xfd, A(AD), 0xfa, q1, 0, 0, 0xfd, 0x0abcdef1u),
	    H(0x49, 8), F(0x2f, 0, 6) | F(6, 8, 4) | F(~0u, 12, 12) | F(1, 25, 2), F(2, 16, 2) | F(5, 24, 3) | F(2, 29, 3),
	    LO(AD) & ~3u, HI(AD), LO(q1), HI(q1), 0x0abcdef1u);
	/* 0x10001 bytes from ..9eff end at ..9f00, 0x101 blocks of 256 bytes on; 4000 cycles are 100 units
	 * of 40; coher_cntl keeps the DEST_BASE_ENA group [14:6] and the CB / DB actions [26:25] */
	OWN("DcbAcquireMem", sceAgcDcbAcquireMem(&c, 0xfd, 0x06227fe2u, 0xfffbffffu, A(AD), 0x10001, 4000),
	    H(0x58, 8), F(1, 31, 1) | F(~0u, 6, 9) | F(3, 25, 2), 0x101u, 0, LO(AD >> 8), HI(AD >> 8), 100, F(0x3ffff, 0, 19));
	OWN("DcbAcquireMem, engine bit 0 clear", sceAgcDcbAcquireMem(&c, 0xfe, 0, 0, A(AD2), 1, 0),
	    H(0x58, 8), 0, 1, 0, LO(AD2 >> 8), HI(AD2 >> 8), 0, 0);
	OWN("AcbAcquireMem", sceAgcAcbAcquireMem(&c, 0xfffbffffu, A(AD), 0x10001, ~0u),
	    H(0x58, 8), 0, 0x101u, 0, LO(AD >> 8), HI(AD >> 8), 0xffffu, F(0x3ffff, 0, 19));
	{
		uint32_t whole[8];
		cb_init(&c, g_mem, 64);
		memcpy(whole, sceAgcDcbAcquireMem(&c, 0, 0, 0x380, A(0x100), ~0ull, 400), sizeof whole);
		cb_init(&c, g_mem, 64);
		p = sceAgcDcbAcquireMem(&c, 0, 0, 0x380, NULL, 0, 400);
		expect("packet: DcbAcquireMem of nothing at 0 is the whole range", memcmp(p, whole, sizeof whole), 0);
	}
	for (uint32_t t = 0; t < 0x40u; t++) {
		if (t == 0x38u || t == 0x39u)   /* 0x39: below; 0x38 stops */
			continue;
		char what[64];
		snprintf(what, sizeof what, "packet: EventWrite type %#x, both queues", t);
		cb_init(&c, g_mem, 64);
		sceAgcDcbEventWrite(&c, (uint8_t)t, A(AD));
		sceAgcAcbEventWrite(&c, (uint8_t)t, A(AD));
		/* event_index 4 on the partial flushes (mesa ac_cmdbuf.h); the compute queue has CS only */
		uint32_t g = t == 0x07u || t == 0x0fu || t == 0x10u ? 4u : 0u, m = t == 0x07u ? 4u : 0u;
		expect(what, g_mem[0] == H(0x46, 2) && g_mem[1] == (F(t, 0, 6) | F(g, 8, 4)) && g_mem[2] == H(0x46, 2) &&
				     g_mem[3] == (F(t, 0, 6) | F(m, 8, 4)) && c.cursor_up == g_mem + 4, 1);
	}
	/* event_index 1 (nvd.h), then the address, its high half whole (PAL PM4_ME_EVENT_WRITE) */
	OWN("DcbEventWrite PIXEL_PIPE_STAT_DUMP", sceAgcDcbEventWrite(&c, 0x39, A(0x89abcdef12345678ull)),
	    H(0x46, 4), F(0x39, 0, 6) | F(1, 8, 4), 0x12345678u, 0x89abcdefu);
	OWN("DcbStallCommandBufferParser", sceAgcDcbStallCommandBufferParser(&c), H(0x42, 2), 0);

	/* registers */
	OWN("DcbSetCxRegistersIndirect", sceAgcDcbSetCxRegistersIndirect(&c, A(AD), 0xffffc123u),
	    H(0x9f, 5), LO(AD) & ~3u, HI(AD), 1u << 31, 0x123u);
	OWN("DcbSetShRegistersIndirect", sceAgcDcbSetShRegistersIndirect(&c, A(AD), 0xffffc123u),
	    H(0x63, 5), LO(AD) & ~3u, HI(AD), 1u << 31, 0x123u);
	OWN("DcbSetUcRegistersIndirect", sceAgcDcbSetUcRegistersIndirect(&c, A(AD), 0xffffc123u),
	    H(0x64, 5), LO(AD) & ~3u, HI(AD), 1u << 31, 0x123u);
	OWN("DcbSetCxRegisterDirect", sceAgcDcbSetCxRegisterDirect(&c, RP(0xabcd1234u, n1)), H(0x69, 3), 0x1234u, n1);
	OWN("DcbSetShRegisterDirect", sceAgcDcbSetShRegisterDirect(&c, RP(0xabcd1234u, n1)), H(0x76, 3), 0x1234u, n1);
	OWN("DcbSetUcRegisterDirect", sceAgcDcbSetUcRegisterDirect(&c, RP(0xabcd1234u, n1)), H(0x79, 3), 0x1234u, n1);
	OWN("CbSetShRegisterRangeDirect of 0", sceAgcCbSetShRegisterRangeDirect(&c, 0xabcd1234u, NULL, 0), H(0x76, 2), 0x1234u);
	OWN("CbSetUcRegisterRangeDirect of 0", sceAgcCbSetUcRegisterRangeDirect(&c, 0xabcd1234u, NULL, 0), H(0x79, 2), 0x1234u);
	/* SET_UCONFIG_REG_INDEX with index 2 of VGT_INDEX_TYPE (RADV's packet for it on GFX9+), the value
	 * in gfx10.json's VGT_DMA_INDEX_TYPE layout: INDEX_TYPE [1:0], RDREQ_POLICY [7:6], REQ_PATH [10] */
	for (unsigned i = 0; i < 12; i++) {
		uint8_t size = (uint8_t)(i / 4), policy = (uint8_t)(i % 4);
		char what[64];
		snprintf(what, sizeof what, "packet: SetIndexSize %u, policy %u, both forms", size, policy);
		cb_init(&c, g_mem, 64);
		sceAgcDcbSetIndexSize(&c, (uint8_t)(size | 0xf0), (uint8_t)(policy | 0xf0));
		sceAgcDcbSetIndexSize_0600(&c, size, policy, 0);
		uint32_t v = F(size, 0, 2) | F(policy, 6, 2) | 1u << 10, r = (0x3090cu - 0x30000u) / 4 | F(2, 28, 4);
		expect(what, g_mem[0] == H(0x7a, 3) && g_mem[1] == r && g_mem[2] == v && !memcmp(g_mem, g_mem + 3, 12) &&
				     c.cursor_up == g_mem + 6, 1);
	}

	/* dispatches */
	OWN("CbDispatch", sceAgcCbDispatch(&c, n1, n2, 7, ~0u), H(0x15, 5), n1, n2, 7, INIT_ALL);
	OWN("DcbDispatchIndirect", sceAgcDcbDispatchIndirect(&c, n1, ~0u), H(0x16, 3), n1, INIT_ALL);
	OWN("AcbDispatchIndirect", sceAgcAcbDispatchIndirect(&c, A(AD), ~0u), H(0x16, 4), LO(AD), HI(AD), INIT_ALL);
	OWN("AcbDispatchIndirect, every other modifier bit", sceAgcAcbDispatchIndirect(&c, A(AD2), ~INIT_ALL | INIT_FIXED),
	    H(0x16, 4), LO(AD2), HI(AD2), INIT_FIXED);

	/* draws. The modifier: stage [31:29], the user SGPRs of the draw index [28:24], the instance offset
	 * [23:19], the start index [18:14] and the vertex offset [13:9], their enables [3], [2], [1], [0],
	 * NOT_EOP [8], USE_VGPRS [4]; stages 3 and 5 count from the HS user data, the others from the GS */
	const uint32_t all = F(3, 29, 3) | F(30, 24, 5) | F(17, 19, 5) | F(9, 14, 5) | F(5, 9, 5) | 1u << 8 | 0x1fu;
	const uint32_t vtx = USER_DATA_HS_0 + 5u, start = USER_DATA_HS_0 + 9u, inst = USER_DATA_HS_0 + 17u,
		       draw = USER_DATA_HS_0 + 30u;
	OWN("DcbSetNumInstances", sceAgcDcbSetNumInstances(&c, n1), H(0x2f, 2), n1);
	OWN("DcbSetIndexBuffer", sceAgcDcbSetIndexBuffer(&c, AD), H(0x26, 3), LO(AD) & ~1u, HI(AD));
	OWN("DcbSetIndexCount", sceAgcDcbSetIndexCount(&c, n1), H(0x13, 2), n1);
	OWN("DcbSetIndexIndirectArgs", sceAgcDcbSetIndexIndirectArgs(&c, AD, 0xffff8765u),
	    H(0x91, 4), LO(AD) & ~0xfu, HI(AD), 0x8765u);
	OWN("DcbSetBaseIndirectArgs, draw", sceAgcDcbSetBaseIndirectArgs(&c, 0, A(AD)), H(0x11, 4), 1, LO(AD) & ~7u, HI(AD));
	OWN("DcbSetBaseIndirectArgs, dispatch (SHADER_TYPE)", sceAgcDcbSetBaseIndirectArgs(&c, 1, A(AD)),
	    H(0x11, 4) | 1u << 1, 1, LO(AD) & ~7u, HI(AD));
	OWN("DcbDrawIndex", sceAgcDcbDrawIndex(&c, n1, A(AD), 0xffffffffu), H(0x27, 6), n1, LO(AD), HI(AD), n1, NOT_EOP);
	OWN("DcbDrawIndexAuto", sceAgcDcbDrawIndexAuto(&c, n1, 0xfffffeffu), H(0x2d, 3), n1, AUTO_INDEX);
	OWN("DcbDrawIndexOffset", sceAgcDcbDrawIndexOffset(&c, n2, n1, 0x100), H(0x35, 5), n1, n2, n1, NOT_EOP);
	OWN("DcbDrawIndirect", sceAgcDcbDrawIndirect(&c, n1, all), H(0x24, 5), n1, vtx, inst, AUTO_INDEX | NOT_EOP);
	OWN("DcbDrawIndirect, no locations", sceAgcDcbDrawIndirect(&c, n1, 0), H(0x24, 5), n1, 0x280u, 0x280u, AUTO_INDEX);
	OWN("DcbDrawIndexIndirect", sceAgcDcbDrawIndexIndirect(&c, n1, all),
	    H(0x25, 5), n1, F(vtx, 0, 16) | F(start, 16, 16), F(inst, 0, 16) | 1u << 28, NOT_EOP);
	OWN("DcbDrawIndexIndirect, stage 1, the vertex offset alone",
	    sceAgcDcbDrawIndexIndirect(&c, n1, F(1, 29, 3) | F(5, 9, 5) | 1u), H(0x25, 5), n1, USER_DATA_GS_0 + 5u, 0x280u, 0);
	OWN("DcbDrawIndirectMulti", sceAgcDcbDrawIndirectMulti(&c, n1, 0xff, 77, A(AD2), 24, all),
	    H(0x79, 3) | CAM, USERDATA_2, ANY, H(0x2c, 10), n1, vtx, inst, F(draw, 0, 16) | 1u << 27 | 1u << 30 | 1u << 31, 77,
	    LO(AD2), HI(AD2), 24, AUTO_INDEX | NOT_EOP, H(0x79, 3) | CAM, USERDATA_2, ANY);
	OWN("DcbDrawIndexIndirectMulti", sceAgcDcbDrawIndexIndirectMulti(&c, n1, 0xff, 77, A(AD2), 24, all),
	    H(0x79, 3) | CAM, USERDATA_2, ANY, H(0x38, 10), n1, F(vtx, 0, 16) | F(start, 16, 16), inst,
	    F(draw, 0, 16) | 1u << 27 | 1u << 28 | 1u << 30 | 1u << 31, 77, LO(AD2), HI(AD2), 24, NOT_EOP,
	    H(0x79, 3) | CAM, USERDATA_2, ANY);
	OWN("DcbDrawIndexIndirectMulti, a direct count", sceAgcDcbDrawIndexIndirectMulti(&c, n1, 0xfe, 77, A(AD2), 24, 0),
	    H(0x79, 3) | CAM, USERDATA_2, ANY, H(0x38, 10), n1, 0x280u, 0x280u, 0x280u, 77, LO(AD2), HI(AD2), 24, 0,
	    H(0x79, 3) | CAM, USERDATA_2, ANY);
	/* opcode 0x3a and its dwords: the contract alone (mesa's table has no such packet) */
	OWN("DcbDrawIndexMultiInstanced", sceAgcDcbDrawIndexMultiInstanced(&c, n1, A(AD), A(AD2), 9, 0x100),
	    H(0x79, 3) | CAM, USERDATA_2, ANY, H(0x3a, 9), n1, LO(AD), HI(AD), 9, LO(AD2), HI(AD2), 9, 0x80u | NOT_EOP,
	    H(0x79, 3) | CAM, USERDATA_2, ANY);
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbDrawIndexMultiInstanced(&c, n1, A(AD), A(AD2), 0, 0);
	expect("packet: DcbDrawIndexMultiInstanced of 0 instances: 1, then the 0 given", p[7] == 1 && p[10] == 0, 1);

	/* flow. The jumps' dw3: ib_size [19:0], chain [20], vmid [27:24], cache_policy [29:28]; pre_ena
	 * [21] on the graphics queue, valid [23] on the compute one */
	OWN("DcbJump", sceAgcDcbJump(&c, 0xff, 0xfe, JT(AD), 0xfff12345u),
	    H(0x3f, 4), LO(AD) & ~3u, HI(AD), 0x12345u | 1u << 20 | 1u << 21 | F(15, 24, 4) | F(2, 28, 2));
	OWN("DcbJump, mode bit 0 clear", sceAgcDcbJump(&c, 0xfe, 0xfd, JT(AD), 0xfff12345u),
	    H(0x3f, 4), LO(AD) & ~3u, HI(AD), 0x12345u | 1u << 21 | F(15, 24, 4) | F(1, 28, 2));
	OWN("AcbJump", sceAgcAcbJump(&c, 0xfd, JT(AD), 0xfff12345u),
	    H(0x3f, 4), LO(AD) & ~3u, HI(AD), 0x12345u | 1u << 20 | 1u << 23 | F(15, 24, 4) | F(1, 28, 2));
	OWN("DcbCondExec", sceAgcDcbCondExec(&c, U32P(AD), 0xffffc123u), H(0x22, 5), LO(AD) & ~3u, HI(AD), 0, 0x123u);
	OWN("AcbCondExec", sceAgcAcbCondExec(&c, U32P(AD), 0xffffc123u), H(0x22, 5), LO(AD) & ~3u, HI(AD), 0, 0x123u);
	OWN("DcbSetPredication", sceAgcDcbSetPredication(&c, 0xff, 0xfd, 0xfe, A(AD), 9),
	    H(0x20, 4), 1u << 8 | F(5, 16, 3), LO(AD) & ~0xfu, HI(AD));
	OWN("DcbSetPredication, the hint", sceAgcDcbSetPredication(&c, 0xfe, 0xfa, 0xff, A(AD), 9),
	    H(0x20, 4), 1u << 12 | F(2, 16, 3), LO(AD) & ~0xfu, HI(AD));
	OWN("CbBranch", sceAgcCbBranch(&c, 0xfe, 0xfd, (const volatile uint64_t *)A(AD), q1, q2, 3, U32P(AD2), 0xabcdeu, 1,
				       U32P(AD2 + 0x100000010ull), 0x54321u),
	    H(0x3f, 14), F(2, 0, 2) | F(5, 8, 3), LO(AD) & ~7u, HI(AD), LO(q1), HI(q1), LO(q2), HI(q2), LO(AD2), HI(AD2),
	    0xabcdeu | F(3, 28, 2), LO(AD2) + 0x10u, HI(AD2) + 1u, 0x54321u | F(1, 28, 2));
	OWN("CbCondWrite", sceAgcCbCondWrite(&c, 0xfffffffdu, 0xfffffffeu, A(AD2), n1, A(AD), n2, 0x0f0f0f0fu),
	    H(0x45, 9), F(5, 0, 3) | 1u << 4 | F(2, 8, 2), LO(AD), HI(AD), n2, 0x0f0f0f0fu, LO(AD2), HI(AD2), n1);
	OWN("AcbAtomicMem", sceAgcAcbAtomicMem(&c, 0xff, 0xfe, A(AD), 0xfffffffdu, q1, q2, 0xffff),
	    H(0x1e, 9), F(0x7f, 0, 7) | F(14, 8, 4) | F(1, 25, 2), LO(AD), HI(AD), LO(q1), HI(q1), LO(q2), HI(q2), 0x1fffu);
	/* nvd.h: SEM_USE_MAILBOX [16], SEM_SEL_SIGNAL_TYPE [20], SEM_SEL [31:29] */
	OWN("AcbMemSemaphore", sceAgcAcbMemSemaphore(&c, A(AD), 0xff, 0xfe, 0xfd),
	    H(0x79, 4), USERDATA_2, ANY, LO(AD), H(0x39, 4), LO(AD) & ~7u, HI(AD), 1u << 16 | F(5, 29, 3));
	expect("packet: AcbMemSemaphore's tag ends in the address's bits 32-47", g_mem[2] & 0xffffu, HI(AD));
	OWN("AcbMemSemaphore, the signal type", sceAgcAcbMemSemaphore(&c, A(AD), 0xfe, 0xff, 0xfe),
	    H(0x79, 4), USERDATA_2, ANY, LO(AD), H(0x39, 4), LO(AD) & ~7u, HI(AD), 1u << 20 | F(6, 29, 3));

	/* the markers' pop and the queue reset: thread-trace user data around an empty register load */
	OWN("DcbPopMarker", sceAgcDcbPopMarker(&c), H(0x79, 3) | CAM, USERDATA_2, ANY);
	uint32_t value = g_mem[2];
	OWN("AcbPopMarker", sceAgcAcbPopMarker(&c), H(0x79, 3), USERDATA_2, value);
	OWN("DcbResetQueue", sceAgcDcbResetQueue(&c, 0xabc, 9), H(0x10, 0x3fff + 2), H(0x79, 4) | CAM, USERDATA_2, ANY, 9u << 2,
	    H(0x9f, 5), 0, 0, 1u << 31, 0, H(0x79, 3) | CAM, USERDATA_2, ANY);
	uint32_t open = g_mem[3], close = g_mem[12];
	expect("packet: DcbResetQueue's tag ends in the op", open & 0xfffu, 0xabc);
	OWN("AcbResetQueue: the two tags alone", sceAgcAcbResetQueue(&c, 0xabc, 9), H(0x79, 4), USERDATA_2, open, 9u << 2,
	    H(0x79, 3), USERDATA_2, close);

	/*
	 * the workload markers. The tag, USERDATA_2/3: 0xcc in the top byte, the stream and the mask of ids, or
	 * 0xcd and id * 32 + stream. The mask's high half: a WRITE_DATA to USERDATA_3 (mesa mec: dst_sel [11:8]
	 * 0 a register, addr_incr [16], cache_policy [26:25]). The stream's word of the table: an ATOMIC_MEM,
	 * GL2_OP_ATOMIC_SWAP_64 or _AND_64 (mesa amd_cp_packets_gfx12.h V_1E1_*)
	 */
	{
		static const uint32_t ids[] = { 44, 2, 17, 58 };
		const uint64_t mask = 1ull << 44 | 1ull << 2 | 1ull << 17 | 1ull << 58, left = ~(1ull << 37);
		const uint64_t word = 0xfe003a000ull + 8 * WL_STREAM, word_b = 0xfe003a000ull + 8 * WL_STREAM_B;
		const uint32_t to_reg = F(0, 8, 4) | F(1, 16, 1) | F(3, 25, 2), userdata_3 = 0x30d0cu / 4;
		const uint32_t swap = F(0x67, 0, 7) | F(2, 8, 4), and_ = F(0x75, 0, 7) | F(2, 8, 4);
		g_test_streams = 1u << WL_STREAM | 1u << WL_STREAM_B;
		OWN("AcbSetWorkloadsActive, four workloads", sceAgcAcbSetWorkloadsActive(&c, WL_STREAM, ids, 4),
		    H(0x79, 4), USERDATA_2, 0xccu << 24 | WL_STREAM, LO(mask), H(0x37, 5), to_reg, userdata_3, 0, HI(mask),
		    H(0x1e, 9), swap, LO(word), HI(word), LO(mask), HI(mask), 0, 0, 0);
		OWN("AcbSetWorkloadsActive, another stream", sceAgcAcbSetWorkloadsActive(&c, WL_STREAM_B, ids + 2, 1),
		    H(0x79, 4), USERDATA_2, 0xccu << 24 | WL_STREAM_B, 1u << 17, H(0x37, 5), to_reg, userdata_3, 0, 0,
		    H(0x1e, 9), swap, LO(word_b), HI(word_b), 1u << 17, 0, 0, 0, 0);
		OWN("AcbSetWorkloadComplete", sceAgcAcbSetWorkloadComplete(&c, WL_STREAM_B, 37),
		    H(0x79, 3), USERDATA_2, 0xcdu << 24 | (37 * 32 + WL_STREAM_B),
		    H(0x1e, 9), and_, LO(word_b), HI(word_b), LO(left), HI(left), 0, 0, 0);
		OWN("AcbSetWorkloadStreamInactive", sceAgcAcbSetWorkloadStreamInactive(&c, WL_STREAM),
		    H(0x79, 4), USERDATA_2, 0xccu << 24 | WL_STREAM, 0, H(0x37, 5), to_reg, userdata_3, 0, 0);
		g_test_streams = 0;
	}

	/* the control: one expected word changed is one mismatch, and a word marked ANY is none */
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbSetNumInstances(&c, n1);
	const uint64_t wrong[2] = { H(0x2f, 2), n1 ^ 1u }, any[2] = { H(0x2f, 2), ANY };
	expect("packet control: a changed word is one mismatch", own_diff("control", p, &c, wrong, 2, false), 1);
	expect("packet control: a packet one dword shorter is seen", own_diff("control", p, &c, any, 1, false), 1);
	printf("[agc_cb] not judged here, no public source: the thread-trace tag values of DcbPopMarker, DcbResetQueue, "
	       "AcbMemSemaphore and the three multi draws, and DcbGetLodStatsGetSize. Checked only against Ariel's own "
	       "spec (research/libSceAgc-spec): the draw location 0x280 for none, 0x80 and the opcode 0x3a of "
	       "DcbDrawIndexMultiInstanced, the jumps' VMID 15, and the workload markers' tags 0xcc and 0xcd, table address, "
	       "atomic command and policies\n");
}

/*
 * The GetSize functions whose writer Ariel does not have: 4 bytes for each dword of the packet in mesa's
 * table (cp_pm4_table_data_gfx11.json, words counted from the header). The end-of-shader release is
 * RELEASE_MEM since GFX9 (sid.h: EVENT_WRITE_EOS "GFX6-8"); the occlusion queries' is the EVENT_WRITE
 * with an address (mesa ac_cmdbuf_cp.c, ZPASS_DONE). The sizes with a writer, but not one of the same
 * name: the bytes that writer moves.
 */
static void test_packet_lengths(void)
{
	static const struct { const char *what; uint32_t (*fn)(void); unsigned dwords; } t[] = {
		{ "AcbAtomicGds is ATOMIC_GDS", sceAgcAcbAtomicGdsGetSize, 11 },
		{ "DcbAtomicGds is ATOMIC_GDS", sceAgcDcbAtomicGdsGetSize, 11 },
		{ "DcbAtomicMem is ATOMIC_MEM", sceAgcDcbAtomicMemGetSize, 9 },
		{ "AcbPrimeUtcl2 is PRIME_UTCL2", sceAgcAcbPrimeUtcl2GetSize, 5 },
		{ "DcbPrimeUtcl2 is PRIME_UTCL2", sceAgcDcbPrimeUtcl2GetSize, 5 },
		{ "AcbQueueEndOfShaderAction is RELEASE_MEM", sceAgcAcbQueueEndOfShaderActionGetSize, 8 },
		{ "DcbQueueEndOfShaderAction is RELEASE_MEM", sceAgcDcbQueueEndOfShaderActionGetSize, 8 },
		{ "DcbSetPredicationDisable is SET_PREDICATION", sceAgcDcbSetPredicationDisableGetSize, 4 },
		{ "DcbSetBoolPredicationEnable is SET_PREDICATION", sceAgcDcbSetBoolPredicationEnableGetSize, 4 },
		{ "DcbSetZPassPredicationEnable is SET_PREDICATION", sceAgcDcbSetZPassPredicationEnableGetSize, 4 },
		{ "DcbEndOcclusionQuery is EVENT_WRITE with an address", sceAgcDcbEndOcclusionQueryGetSize, 4 },
	};
	char what[96];
	for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) {
		snprintf(what, sizeof what, "length: %s", t[i].what);
		expect(what, t[i].fn(), t[i].dwords * 4u);
	}
	expect("length: DcbBeginOcclusionQuery(0) is EVENT_WRITE with an address", sceAgcDcbBeginOcclusionQueryGetSize(0), 16);

	struct cb c;
	static const uint32_t v[5] = { 1, 2, 3, 4, 5 };
	expect("length: CbQueueEndOfPipeAction is what CbReleaseMem writes",
	       MOVED(sceAgcCbReleaseMem(&c, 0x28, 0, 1, 0, NULL, 1, 1, 0, 1, 0, 0)), sceAgcCbQueueEndOfPipeActionGetSize());
	expect("length: DcbSetBaseDispatchIndirectArgs is what DcbSetBaseIndirectArgs(1) writes",
	       MOVED(sceAgcDcbSetBaseIndirectArgs(&c, 1, NULL)), sceAgcDcbSetBaseDispatchIndirectArgsGetSize());
	expect("length: the WaitOnAddress sizes are the wait frames (32-bit, 64-bit; both queues)",
	       MOVED(sceAgcDcbWaitRegMem(&c, 0, 3, 0, 0, NULL, 0, 0, 0)) == sceAgcDcbWaitOnAddressGetSize(0) &&
		       MOVED(sceAgcDcbWaitRegMem(&c, 1, 3, 0, 0, NULL, 0, 0, 0)) == sceAgcDcbWaitOnAddressGetSize(1) &&
		       MOVED(sceAgcAcbWaitRegMem(&c, 0, 3, 0, NULL, 0, 0, 0)) == sceAgcAcbWaitOnAddressGetSize(0) &&
		       MOVED(sceAgcAcbWaitRegMem(&c, 1, 3, 0, NULL, 0, 0, 0)) == sceAgcAcbWaitOnAddressGetSize(1), 1);
	expect("length: CbDispatch writes CbDispatchGetSize", MOVED(sceAgcCbDispatch(&c, 1, 1, 1, 0)), sceAgcCbDispatchGetSize());
	expect("length: CbNop(7) writes CbNopGetSize(7)", MOVED(sceAgcCbNop(&c, 7)), sceAgcCbNopGetSize(7));
	expect("length: CbSetShRegisterRangeDirect(5) writes its GetSize",
	       MOVED(sceAgcCbSetShRegisterRangeDirect(&c, 0x20c, v, 5)), sceAgcCbSetShRegisterRangeDirectGetSize(5));
}

#ifdef HAVE_PROSPER_ROWS
#include "../private/prosper-rows/agc_cb_rows.inc"
#endif
#ifdef HAVE_WORKLOAD_ROWS
#include "../private/prosper-rows/workload_rows.inc"
#endif

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);

	/* 0. the wait, DMA_DATA and COPY_DATA writers, field by field (first: see test_wait_rules) */
	test_wait_rules();
	test_copy_rules();

	/* 1. the packet of each writer, field by field, and the lengths of the ones with no writer */
	test_own_packets();
	test_packet_lengths();

	/* 2. a typical end-of-pipe release, decoded field by field */
	static uint64_t label;
	struct cb c;
	cb_init(&c, g_mem, 64);
	uint32_t *p = sceAgcCbReleaseMem(&c, 0x28, 0x0a5, 1, 2, &label, 2, 0x1122334455667788ull, 0, 1, 3, 0x4567);
	struct rm r = decode(p);
	expect("opcode RELEASE_MEM", r.op, 0x49);
	expect("count field (8 dwords)", r.count, 6);
	expect("event BOTTOM_OF_PIPE_TS", r.event, 0x28);
	expect("event index 5", r.index, 5);
	expect("gcr", r.gcr, 0x0a5);
	expect("cache policy", r.cache, 2);
	expect("dst", r.dst, 1);
	expect("int sel", r.isel, 3);
	expect("data sel", r.dsel, 2);
	expect("address", (long long)r.addr, (long long)(uintptr_t)&label);
	expect("data", (long long)r.data, 0x1122334455667788ll);
	expect("context id", r.ctx, 0x4567);
	expect("reserved bits of dword 1 clear", p[1] & ~(0x3fu | 0xfu << 8 | 0xfffu << 12 | 3u << 25), 0);
	expect("reserved bits of dword 2 clear", p[2] & ~(3u << 16 | 7u << 24 | 7u << 29), 0);
	expect("cursor moved 8 dwords", c.cursor_up - g_mem, 8);

	/* 3. event index 6 only for CS_DONE / PS_DONE (mesa ac_emit_cp_release_mem) */
	static const uint8_t ev[] = { 0x14, 0x2e, 0x2f, 0x30, 0x31 };
	static const unsigned want_index[] = { 5, 5, 6, 6, 5 };
	for (unsigned i = 0; i < 5; i++) {
		cb_init(&c, g_mem, 64);
		p = sceAgcCbReleaseMem(&c, ev[i], 0, 1, 0, &label, 1, 7, 0, 1, 0, 0);
		char what[48];
		snprintf(what, sizeof what, "event %#x index", ev[i]);
		expect(what, decode(p).index, want_index[i]);
	}

	/* 4. GDS data: dw_offset | dwords << 16 in the data words (mesa sid.h EOP_DATA_GDS) */
	cb_init(&c, g_mem, 64);
	p = sceAgcCbReleaseMem(&c, 0x28, 0, 1, 0, &label, 5, 0, 0x30, 2, 0, 0);
	expect("gds data sel", decode(p).dsel, 5);
	expect("gds data words", (long long)decode(p).data, 0x00020030);

	/* 5. the cursors, reserved_dw and the title's callback */
	cb_init(&c, g_mem, 10);
	c.reserved_dw = 2;
	p = sceAgcCbReleaseMem(&c, 0x28, 0, 1, 0, &label, 2, 1, 0, 1, 0, 0);
	expect("8 of 10 dwords with 2 reserved: fits", p == g_mem, 1);
	g_cb_calls = 0;
	c.callback = grow;
	c.user_data = (void *)0x1234;
	p = sceAgcCbReleaseMem(&c, 0x28, 0, 1, 0, &label, 2, 1, 0, 1, 0, 0);
	expect("no room: the callback runs once", g_cb_calls, 1);
	expect("the callback is asked for 8 + reserved", g_cb_asked, 10);
	expect("the packet goes to the callback's memory", p == g_more, 1);
	expect("and the cursor moves there", c.cursor_up - g_more, 8);
	expect("its first word", g_more[0], 0xc0064900u);

	cb_init(&c, g_mem, 4);
	expect("full, no callback: stops", stops_with(&c), 7);
	c.callback = refuse;
	expect("full, the callback says false: stops", stops_with(&c), 7);
	cb_init(&c, g_mem, 64);
	c.cursor_up = g_mem + 40;
	c.cursor_down = g_mem + 20;
	expect("cursors out of order: stops", stops_with(&c), 7);
	expect("a null buffer: stops", stops_with(NULL), 7);

	/* 6. ACQUIRE_MEM: title A's own call decoded (eboot.bin+0x3ac9dc:
	 * engine 0, cbDbOp 0, GCR 0x280, its command memory, 400 cycles). Field positions from the
	 * kernel: gfx_v10_0_emit_mem_sync's dword order, nvd.h PACKET3_ACQUIRE_MEM_GCR_CNTL_* */
	static uint32_t cmd[0x400] __attribute__((aligned(256)));
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbAcquireMem(&c, 0, 0, 0x280, cmd + 3, sizeof cmd - 12, 400);
	expect("acquire opcode", (p[0] >> 8) & 0xff, 0x58);
	expect("acquire count field", (p[0] >> 16) & 0x3fff, 6);
	expect("acquire engine PFP (bit 31 clear), no CP_COHER_CNTL bits", p[1], 0);
	expect("acquire base, 256-byte units", p[4] | (uint64_t)p[5] << 32, (long long)((uintptr_t)cmd >> 8));
	expect("acquire size: the range rounded out to whole 256-byte blocks", p[2] | (uint64_t)p[3] << 32,
	       sizeof cmd / 256);
	expect("acquire poll interval 400 / 40", p[6], 10);
	expect("acquire GLK_INV (bit 7) | GL1_INV (bit 9)", p[7], 1u << 7 | 1u << 9);
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbAcquireMem(&c, 1, 0, 0, (const void *)(uintptr_t)0x1ff, 2, 0);
	expect("acquire: 2 bytes across a 256-byte boundary are 2 blocks", p[2], 2);
	expect("acquire: and start at the lower one", p[4], 1);
	expect("acquire: engine 1 is bit 31", p[1], 0x80000000u);
	expect("acquire: cbDbOp bit 0 stops", acquire_stops(1u, 0, 0x1000, 0x100, 0), 7);
	expect("acquire: GCR_RANGE_IS_PA stops", acquire_stops(0, 1u << 18, 0x1000, 0x100, 0), 7);
	expect("acquire: size 0 at a base other than 0 stops", acquire_stops(0, 0, 0x1000, 0, 0), 7);
	expect("acquire: a range past 40 bits stops", acquire_stops(0, 0, 1ull << 48, 0x100, 0), 7);
	expect("acquire: a poll interval past 16 bits stops", acquire_stops(0, 0, 0x1000, 0x100, 40u * 0x10000), 7);
	/* title A's second acquire (20261107-220844-system): CB0-7 + DB DEST_BASE_ENA, base 0x100, size ~0 */
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbAcquireMem(&c, 0, 0x7fc0, 0x380, (const void *)(uintptr_t)0x100, ~0ull, 400);
	expect("acquire: CB0-7 and DB DEST_BASE_ENA kept (0x7fc0)", p[1], 0x7fc0u);
	expect("acquire: size ~0 from 0x100 is the console's whole range, base 1",
	       p[4] == 1 && p[5] == 0 && p[2] == 0xfffffffeu && p[3] == 0xffu, 1);
	expect("acquire: GCR 0x380 kept", p[7], 0x380u);
	expect("acquire: a cbDbOp bit outside both masks (DEST_BASE_0_ENA) stops", acquire_stops(1u, 0, 0x1000, 0x100, 0), 7);
	expect("acquire: size ~0 from 0x200 stops", acquire_stops(0, 0, 0x200, ~0ull, 0), 7);
	expect("acquire control: size ~0 from 0x1ff does not stop", acquire_stops(0, 0, 0x1ff, ~0ull, 0), 0);
	/* 7. LOAD_CONTEXT_REG_INDEX (sceAgcDcbSetCxRegistersIndirect): a real array decoded with PAL's field positions (ordinal 2
	 * index bit 0, address bits 2-31; ordinal 4 data_format bit 31; ordinal 5 num_dwords 14 bits) */
	static uint32_t pairs[8] __attribute__((aligned(8))) = { 0x191, 0, 0x192, 0x401, 0x10000002u, 2, 0x3ff, 7 };
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbSetCxRegistersIndirect(&c, pairs, 4);
	expect("cx indirect opcode 0x9F", (p[0] >> 8) & 0xff, 0x9f);
	expect("cx indirect count field (5 dwords)", (p[0] >> 16) & 0x3fff, 3);
	expect("cx indirect index 0 (direct address)", p[1] & 1u, 0);
	expect("cx indirect address", p[1] | (uint64_t)p[2] << 32, (long long)(uintptr_t)pairs);
	expect("cx indirect offset_and_data, reg_offset 0", p[3], 0x80000000u);
	expect("cx indirect: 4 pairs", p[4], 4);
	expect("cx indirect: the array untouched", pairs[4] == 0x10000002u && pairs[5] == 2, 1);
	/* 8. SET_SH_REG (sceAgcCbSetShRegisterRangeDirect): three values decoded with the kernel's layout ([K-NVD]
	 * PACKET3_SET_SH_REG 0x76: count field = body dwords - 1, dw1 offset, the values) */
	static const uint32_t vals[3] = { 0x229079c, 0, 0x402c0040 };
	cb_init(&c, g_mem, 64);
	p = sceAgcCbSetShRegisterRangeDirect(&c, 0x20c, vals, 3);
	expect("sh range: opcode 0x76, count field 3", p[0], 0xc0037600u);
	expect("sh range: offset and values", p[1] == 0x20c && p[2] == vals[0] && p[3] == vals[1] && p[4] == vals[2], 1);
	expect("sh range: cursor moved 5", c.cursor_up - g_mem, 5);
	/* a null values pointer reserves the body for the title (title B's wrapper fills it) */
	cb_init(&c, g_mem, 64);
	memset(g_mem, 0x5a, 5 * 4);
	p = sceAgcCbSetShRegisterRangeDirect(&c, 0x20c, NULL, 3);
	expect("sh range: null values reserve 3 zeroed dwords", p[0] == 0xc0037600u && p[1] == 0x20c && p[2] == 0 &&
	       p[3] == 0 && p[4] == 0 && c.cursor_up - g_mem == 5, 1);
	expect("sh range: null values with a count do not stop", sh_range_stops(1, 0), 0);
	expect("sh range: a count above 14 bits stops", sh_range_stops(0x4000, 1), 7);

	/* 9. DISPATCH_DIRECT (sceAgcCbDispatch): the initiator's kept bits, named from gfx10.json COMPUTE_DISPATCH_INITIATOR */
	cb_init(&c, g_mem, 64);
	p = sceAgcCbDispatch(&c, 16384, 1, 1, 0x8000u | 0x20u | 0x2000u | 0x18u | 0x100u);
	expect("dispatch: CS_W32_EN, TUNNEL_ENABLE, USE_THREAD_DIMENSIONS, ORDERED_APPEND kept, bit 8 dropped",
	       p[4], 0x8000u | 0x2000u | 0x20u | 0x18u | 0x41u);
	expect("dispatch: cursor moved 5", c.cursor_up - g_mem, 5);

	/* 10. markers: Pop is in test_own_packets; Push = a
	 * NOP ([K-NVD] PACKET3_NOP 0x10) holding the text, NUL-terminated, padded to dwords */
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbPushMarker(&c, "Compute", 0xff00ff);
	expect("push marker: NOP, 2 body dwords for 7 characters + NUL", p[0], 0xc0011000u);
	expect("push marker: the text and its NUL", memcmp(p + 1, "Compute", 8), 0);
	expect("push marker: 3 dwords", c.cursor_up - g_mem, 3);
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbPushMarker(&c, "Draw", 0);
	expect("push marker: 4 characters + NUL need 2 dwords, the rest zero", p[0] == 0xc0011000u && p[2] == 0, 1);
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbPushMarker(&c, NULL, 0);
	expect("push marker: no text is one zero dword", p[0] == 0xc0001000u && p[1] == 0 && c.cursor_up == g_mem + 2, 1);

	/* 11. EVENT_WRITE: two dwords; index 4 on the partial flushes (mesa ac_cmdbuf.h, AnyPS5); 0x38 and types above 0x3f stop;
	 * 0x39 (its words: test_own_packets) stops on an address the DBs cannot write to */
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbEventWrite(&c, 0x07, NULL);
	expect("event write: CS_PARTIAL_FLUSH index 4", p[0] == 0xc0004600u && p[1] == 0x407u, 1);
	p = sceAgcDcbEventWrite(&c, 0x0f, NULL);
	expect("event write: VS_PARTIAL_FLUSH index 4", p[1], 0x40fu);
	p = sceAgcDcbEventWrite(&c, 0x10, NULL);
	expect("event write: PS_PARTIAL_FLUSH index 4", p[1], 0x410u);
	expect("event write: 3 packets, 6 dwords", c.cursor_up - g_mem, 6);
	expect("event write: type 0x40 stops", event_stops(0x40) != 0, 1);
	expect("event write: PIXEL_PIPE_STAT_CONTROL stops", event_stops(0x38) != 0, 1);
	expect("event write: PIXEL_PIPE_STAT_DUMP to address 0 stops", event_stops(0x39), 7);
	expect("event write: PIXEL_PIPE_STAT_DUMP off 8 bytes stops", event_stops_at(0x39, 0x1004), 7);
	expect("event write control: PIXEL_PIPE_STAT_DUMP on 8 bytes does not stop", event_stops_at(0x39, 0x1008), 0);
	expect("event write control: type 0x3f does not stop", event_stops(0x3f), 0);

	/* 12. index size (the packet: test_own_packets): type 3 and a non-zero object id stop */
	expect("index size: type 3 stops", index_size_stops(3, 0, 0) != 0, 1);
	expect("index size: perInstanceObjectId 1 stops", index_size_stops(1, 0, 1) != 0, 1);
	expect("index size control: 16-bit, bypass does not stop", index_size_stops(0, 2, 0), 0);

	/* 14. indexed draw (the packet: test_own_packets): NOT_EOP from
	 * the modifier's bit 8 (AnyPS5); a modifier bit above 31 stops */
	cb_init(&c, g_mem, 64);
	p = sceAgcDcbDrawIndex(&c, 6, (const void *)(uintptr_t)0x1000, 0x100);
	expect("draw index: modifier bit 8 alone is NOT_EOP", p[5], 0x20u);
	p = sceAgcDcbDrawIndex(&c, 6, (const void *)(uintptr_t)0x1000, 0xfffffeffu);
	expect("draw index: every other low modifier bit is dropped", p[5], 0);
	expect("draw index: a modifier bit above 31 stops", draw_stops(1ull << 32) != 0, 1);
	expect("draw index control: modifier 0xffffffff does not stop", draw_stops(0xffffffffu), 0);

	/* 15. NOP padding: size 1 is mesa's PKT3_NOP_PAD (sid.h, "header-only version": opcode 0x10, count
	 * 0x3fff); size n a NOP of n dwords in all */
	cb_init(&c, g_mem, 64);
	p = sceAgcCbNop(&c, 1);
	expect("nop: size 1 is the header-only NOP", p[0] == 0xffff1000u && c.cursor_up - g_mem == 1, 1);
	p = sceAgcCbNop(&c, 4);
	expect("nop: size 4 is a NOP with 3 body dwords", p[0], 0xc0021000u);
	expect("nop: zero body, 5 dwords in all", p[1] == 0 && p[2] == 0 && p[3] == 0 && c.cursor_up - g_mem == 5, 1);
	expect("nop: size 0 stops", nop_stops(0) != 0, 1);
	expect("nop: size 0x4002 stops", nop_stops(0x4002) != 0, 1);
	expect("nop control: size 2 does not stop", nop_stops(2), 0);

	/* 16. write data: the WRITE_DATA head with PAL's field positions, AnyPS5's argument mapping */
	{
		static const uint32_t d3[3] = { 0xdeadbeefu, 0x12345678u, 0x0badf00du };
		cb_init(&c, g_mem, 64);
		p = sceAgcDcbWriteData(&c, 0xb, 3, 0x123456789abcull, d3, 3, 1, 1);
		expect("write data: header count 2 + 3 data dwords (mesa PKT3(WRITE_DATA, 2 + size))", p[0], 0xc0053700u);
		expect("write data: PFP (bit 30), memory (5 << 8), no increment (bit 16), confirm (bit 20), bypass (3 << 25)",
		       p[1], 1u << 30 | 5u << 8 | 1u << 16 | 1u << 20 | 3u << 25);
		expect("write data: the address", p[2] == 0x56789abcu && p[3] == 0x1234u, 1);
		expect("write data: the data copied, 7 dwords in all",
		       p[4] == d3[0] && p[5] == d3[1] && p[6] == d3[2] && c.cursor_up - g_mem == 7, 1);
		p = sceAgcDcbWriteData(&c, 0xa, 0, 0x1000, d3, 1, 0, 0);
		expect("write data: ME, memory, the rest 0 is RADV's head without WR_CONFIRM", p[1], 5u << 8);
		p = sceAgcDcbWriteData(&c, 4, 0, 0, d3, 1, 0, 1);
		expect("write data: title A's dst 4 is ME, TC_L2 (2 << 8), confirm", p[1], 2u << 8 | 1u << 20);
		expect("write data: its null address kept for the later patch", p[2] == 0 && p[3] == 0, 1);
		expect("write data: a register destination stops (exit 7)", write_data_stops(0, 0x1000, 1), 7);
		expect("write data: GDS (dst_sel 3) stops", write_data_stops(6, 0x1000, 1), 7);
		expect("write data: an unaligned address stops", write_data_stops(0xa, 0x1002, 1), 7);
		expect("write data: 0 dwords stops", write_data_stops(0xa, 0x1000, 0), 7);
		expect("write data control: memory, aligned, 1 dword does not stop", write_data_stops(0xa, 0x1000, 1), 0);
	}

	/* 17. wait: the graphics queue's 64-bit frame (test_wait_rules has the compute one). Fields from
	 * mesa cp_pm4_table_data_gfx11.json WAIT_REG_MEM64: function 6 [2:0], mem_space 1 [4], engine_sel 1
	 * [9:8] from operation bit 0, cache_policy 1 [26:25], the address, reference, mask, the poll
	 * interval in units of 40 cycles; the tags as research/clean-room/av-agc/packet-writers.md 3.6 requires them */
	{
		static const uint32_t w64[16] = { 0xc0027904u, 0x342u, 0xc8022a5bu, 0x3c6d9effu, 0xc0079300u, 0x02000116u,
						  0x3c6d9ef8u, 0x2a5bu, 0x0a0b0c0du, 0x01020304u, 0xfefefefeu, 0x7f7f7f7fu,
						  25u, 0xc0017904u, 0x342u, 0xc8000000u };
		cb_init(&c, g_mem, 64);
		p = sceAgcDcbWaitRegMem(&c, 1, 6, 1, 1, A(0x2a5b3c6d9effull), 0x010203040a0b0c0dull, 0x7f7f7f7ffefefefeull, 1000);
		int wbad = 0, wctl = 0;
		for (int k = 0; k < 16; k++) {
			wbad += p[k] != w64[k];
			wctl += p[k] != (w64[k] ^ (k == 5 ? 0x100u : 0u));
		}
		expect("wait 64: the graphics frame", wbad, 0);
		expect("wait 64: 16 dwords", c.cursor_up - g_mem, 16);
		expect("wait 64 control: one expected word changed is one mismatch", wctl, 1);
		cb_init(&c, g_mem, 64);
		p = sceAgcDcbWaitRegMem(&c, 0, 3, 0, 0, (const void *)(uintptr_t)0, 1, 0xffffffffu, 0x40);
		expect("wait 32: tag 0xc801 and a null address kept for the patch", p[2] == 0xc8010000u && p[3] == 0, 1);
		expect("wait 32: WAIT_REG_MEM, 7 dwords", p[4], 0xc0053c00u);
		expect("wait 32: equal | MEM_SPACE, mesa's flags", p[5], 0x13u);
		expect("wait 32: reference, mask, poll 0x40 / 40", p[8] == 1 && p[9] == 0xffffffffu && p[10] == 1, 1);
		expect("wait 32: closing tag, 14 dwords", p[13] == 0xc8000000u && c.cursor_up - g_mem == 14, 1);
		expect("wait: an unaligned address does not stop", wait_stops(1, 0x1004, 0), 0);
		expect("wait: compare function 7 stops", wait_stops(0, 0x1000, 7), 7);
		expect("wait control: a 4-aligned 32-bit wait does not stop", wait_stops(0, 0x1004, 3), 0);
	}

	/* 18. title A's fence: a 10-dword NOP holds the label, WRITE_DATA / RELEASE_MEM / the wait
	 * frame are built with null addresses, the payload is found (type 0: cmd + 2)
	 * and the three addresses are patched */
	{
		static uint32_t v;
		cb_init(&c, g_mem, 64);
		uint32_t *nop = sceAgcCbNop(&c, 10);
		uint32_t *wd = sceAgcDcbWriteData(&c, 4, 0, 0, &v, 1, 0, 1);
		uint32_t *rm = sceAgcCbReleaseMem(&c, 0x2d, 0, 1, 0, NULL, 1, 1, 0, 1, 0, 0);
		uint32_t *wt = sceAgcDcbWaitRegMem(&c, 0, 3, 0, 0, NULL, 1, 0xffffffffu, 400);
		uint32_t *pl = NULL;
		expect("payload: answers 0", sceAgcGetDataPacketPayloadAddress_0090(&pl, nop, 0), 0);
		expect("payload: type 0 is cmd + 2", pl - nop, 2);
		uint32_t *one = NULL;
		sceAgcGetDataPacketPayloadAddress_0090(&one, wd, 1);
		expect("payload: type 1 is cmd + 2", one - wd, 2);
		uint64_t label = ((uint64_t)(uintptr_t)pl + 7u) & ~(uint64_t)7u;
		expect("fence: the label rounded to 8 lies in the NOP's body",
		       label >= (uint64_t)(uintptr_t)(nop + 1) && label + 4 <= (uint64_t)(uintptr_t)(nop + 10), 1);
		uint32_t before[40];
		memcpy(before, g_mem, sizeof before);
		sceAgcWriteDataPatchSetAddressOrOffset(wd, label);
		sceAgcWaitRegMemPatchAddress(wt, (const void *)(uintptr_t)label);
		sceAgcQueueEndOfPipeActionPatchAddress(rm, (const void *)(uintptr_t)label);
		expect("fence: WRITE_DATA dw2-3 = the label", wd[2] == (uint32_t)label && wd[3] == (uint32_t)(label >> 32), 1);
		expect("fence: RELEASE_MEM dw3-4 = the label", rm[3] == (uint32_t)label && rm[4] == (uint32_t)(label >> 32), 1);
		expect("fence: the wait's tag carries the label",
		       wt[2] == (0xc8010000u | (uint32_t)(label >> 32)) && wt[3] == (uint32_t)label, 1);
		expect("fence: WAIT_REG_MEM dw2-3 = the label", wt[6] == (uint32_t)label && wt[7] == (uint32_t)(label >> 32), 1);
		int changed = 0;
		for (int k = 0; k < 40; k++)
			changed += g_mem[k] != before[k];
		int want = 4 + ((label >> 32) ? 4 : 0); /* low words: wd, rm, tag, wait; high: the same four */
		expect("fence: only the address words changed", changed, want);
		expect("patch: WriteData on the RELEASE_MEM stops", patch_stops(1, rm, label), 7);
		expect("patch: ReleaseMem on the WRITE_DATA stops", patch_stops(3, wd, label), 7);
		expect("patch: WaitRegMem on the WAIT_REG_MEM itself (no tag) stops", patch_stops(2, wt + 4, label), 7);
		expect("patch: WaitRegMem with an unaligned label stops", patch_stops(2, wt, label + 2), 7);
		expect("payload: type 2 stops", patch_stops(0, nop, 2), 7);
		static uint32_t pad = 0xffff1000u;
		expect("payload: the header-only NOP stops", patch_stops(0, &pad, 0), 7);
		wt[13] ^= 1u;
		expect("patch: a wait frame with a damaged closing tag stops", patch_stops(2, wt, label), 7);
		wt[13] ^= 1u;
		expect("patch control: the same three patches on the right packets do not stop",
		       patch_stops(1, wd, label) + patch_stops(2, wt, label) + patch_stops(3, rm, label), 0);
	}

	/* 19. flip: a port not open answers null with nothing written; an open port gets Ariel's 7-dword NOP (agc_private.h) */
	{
		cb_init(&c, g_mem, 64);
		g_mem[0] = 0x5a5a5a5au;
		expect("flip: a port not open answers null", sceAgcDcbSetFlip(&c, 7, 0, 1, 0) == NULL, 1);
		expect("flip: and writes nothing", c.cursor_up - g_mem == 0 && g_mem[0] == 0x5a5a5a5au, 1);
		p = sceAgcDcbSetFlip(&c, 1, 2, 4, (int64_t)0x8000000000000007ull);
		expect("flip: a NOP of 7 dwords (count 5), the CP skips it", p[0], 0xc0051000u);
		expect("flip: the magic, its first byte 0", p[1] == 0x50494c00u && ((uint8_t *)(p + 1))[0] == 0, 1);
		expect("flip: handle, index, mode", p[2] == 1 && p[3] == 2 && p[4] == 4, 1);
		expect("flip: the 64-bit argument", p[5] == 7 && p[6] == 0x80000000u, 1);
		expect("flip: 7 dwords in all", c.cursor_up - g_mem, 7);
		p = sceAgcDcbSetFlip(&c, 1, -1, 1, 0);
		expect("flip: a blank flip (index -1)", p[3], 0xffffffffu);
		cb_init(&c, g_mem, 64);
		p = sceAgcDcbPushMarker(&c, "", 0);
		expect("flip control: an empty marker is 2 dwords, not a flip", ((p[0] >> 16) & 0x3fffu) + 2, 2);
		expect("flip: mode 7 stops", flip_stops(0, 7), 7);
		expect("flip: mode 0 stops", flip_stops(0, 0), 7);
		expect("flip: index 16 stops", flip_stops(16, 1), 7);
		expect("flip: index -3 stops", flip_stops(-3, 1), 7);
		expect("flip control: index -2 (black), mode 6 does not stop", flip_stops(-2, 6), 0);
	}

	/* 20. reset queue (the frame: test_own_packets): title A's call (0x3ff, 0) */
	{
		cb_init(&c, g_mem, 64);
		g_mem[13] = 0x5a5a5a5au;
		p = sceAgcDcbResetQueue(&c, 0x3ff, 0);
		expect("reset queue: returns the start, 13 dwords, nothing past them",
		       p == g_mem && c.cursor_up - g_mem == 13 && g_mem[13] == 0x5a5a5a5au, 1);
		expect("reset queue: title A's op and state", (p[3] & 0xfffu) == 0x3ffu && p[4] == 0, 1);
		expect("reset queue: op 0x1000 stops", reset_stops(0x1000, 0), 7);
		expect("reset queue: state 16 stops", reset_stops(0, 16), 7);
		expect("reset queue control: (0xfff, 0xf) does not stop", reset_stops(0xfff, 0xf), 0);
	}

	/* 21. rendering wait: a port not open answers null with nothing written; an open port gets Ariel's 4-dword NOP */
	{
		cb_init(&c, g_mem, 64);
		g_mem[0] = 0x5a5a5a5au;
		expect("wait: a port not open answers null", sceAgcDcbWaitUntilSafeForRendering(&c, 7, 2) == NULL, 1);
		expect("wait: and writes nothing", c.cursor_up - g_mem == 0 && g_mem[0] == 0x5a5a5a5au, 1);
		p = sceAgcDcbWaitUntilSafeForRendering(&c, 1, 2);
		expect("wait: a NOP of 4 dwords (count 2)", p[0], 0xc0021000u);
		expect("wait: the magic, its first byte 0", p[1] == 0x54494100u && ((uint8_t *)(p + 1))[0] == 0, 1);
		expect("wait: handle, index", p[2] == 1 && p[3] == 2, 1);
		expect("wait: 4 dwords in all", c.cursor_up - g_mem, 4);
		expect("wait: index 16 stops", render_wait_stops(16), 7);
		expect("wait control: index 15 does not stop", render_wait_stops(15), 0);
	}

	/* 22. DRAW_INDEX_AUTO (the packet: test_own_packets): NOT_EOP from the modifier's bit 8 and its absence with bit 32 (AnyPS5) */
	{
		cb_init(&c, g_mem, 64);
		p = sceAgcDcbDrawIndexAuto(&c, 3, 0x100u);
		expect("draw auto control: modifier bit 8 is NOT_EOP (bit 5) with AUTO_INDEX", p[2], 0x22u);
		p = sceAgcDcbDrawIndexAuto(&c, 3, 0x100000100ull);
		expect("draw auto: bit 32 drops NOT_EOP (AnyPS5)", p[2], 2u);
	}

	/* 23. batch 1a (research/libSceAgc-spec/batch-1a-batch-3-lots-12a-12b.md) */
	test_batch1a();
	test_ctx_ops();

	/* 24. lot 12a, the GetSize functions */
	test_lot12a();
	test_lot12e();

	/* 25. lot 12b, the direct register writers and four flow packets */
	test_lot12b();

	/* 26. lot 12d-3, the patches, SetNop and the packet predicate */
	test_lot12d3();
	test_lot12f();
	test_lot12g();
	test_lot12h();

	/* 27. a null cursor_down is the top (title C's compute buffer) */
	test_null_cursor_down();

	/* 28. the Acb packets in the graphics ring's form (compute-queue amendment 1) */
	test_engine_forms();

	/* 29. class A, step 1: the Acb markers and flow writers */
	test_class_a1();

	/* 30. class A, step 2: the Acb atomic and semaphore writers */
	test_class_a2();
	test_class_a3();

	/* the local comparison with measured rows, when they are supplied (see the header above) */
#ifdef HAVE_PROSPER_ROWS
	test_prosper_rows();
#else
	printf("[agc_cb] the local comparison with measured console rows was not run "
	       "(private/prosper-rows/agc_cb_rows.inc is not here)\n");
#endif
#ifdef HAVE_WORKLOAD_ROWS
	test_workload_rows();
#else
	printf("[agc_cb] the local comparison with the measured workload packets was not run "
	       "(private/prosper-rows/workload_rows.inc is not here)\n");
#endif

	printf("[agc_cb] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
