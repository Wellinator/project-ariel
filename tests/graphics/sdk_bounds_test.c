// SPDX-License-Identifier: MIT
/*
 * Project Ariel - the SDK's bounds, CPU only (docs/REVIEW-2026-11-12/audits-c4-c6.md, "C6, done").
 *
 * Each check is a request the code before review C6 accepted (a wrapped sum or count passed the
 * room check, a reserved bit written, a NULL block read) and must now refuse or mask:
 *   - ariel_cmd_set_scissor(): x + w wrapping past 16384;
 *   - ariel_frame_alloc(): an align-up or off + size wrapping past the scratch size;
 *   - ariel_pm4_fill_dw(): the chunk count wrapping to a few dwords (the fill would then write past
 *     the command buffer; only the count is called here, never the fill);
 *   - ariel_cmd_set_sh_regs(): a run past the SH range's end (mesa sid.h SI_SH_REG_END 0xC000);
 *   - ariel_cmd_dispatch(): COMPUTE_PGM_HI is DATA[7:0] (gfx10.json), a va32 address's high bits
 *     masked off;
 *   - ariel_frame_dispatch(): a NULL argument block with arg_bytes > 0 refused, not copied (run in a
 *     child process, so the old code's crash is seen as a failed check).
 * The valid neighbour of each request is checked too, so a check that refuses everything fails.
 */
#include <inttypes.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "ariel/cmdbuf.h"
#include "ariel/compute.h"
#include "ariel/draw.h"
#include "ariel/pm4.h"
#include "ariel/ring.h"

static unsigned g_checks, g_fail;

static void check(bool ok, const char *fmt, ...)
{
	g_checks++;
	if (ok)
		return;
	g_fail++;
	va_list ap;
	va_start(ap, fmt);
	printf("[bad] ");
	vprintf(fmt, ap);
	printf("\n");
	va_end(ap);
}

static uint32_t g_ib[4096];

static void begin(struct ariel_cmdbuf *cb)
{
	struct ariel_alloc m = { .va = 0x200000, .cpu = g_ib, .size = sizeof g_ib };
	memset(g_ib, 0, sizeof g_ib);
	ariel_cmd_begin(cb, &m);
}

static void scissor(void)
{
	struct ariel_cmdbuf cb;
	begin(&cb);
	check(ariel_cmd_set_scissor(&cb, 0, 0, 16384, 16384), "scissor: the full 16384 x 16384 refused");
	begin(&cb);
	check(!ariel_cmd_set_scissor(&cb, 0xFFFFFFFFu, 0, 1, 1), "scissor: x 0xFFFFFFFF, w 1 (sum wraps to 0) taken");
	begin(&cb);
	check(!ariel_cmd_set_scissor(&cb, 0, 16, 1, 0xFFFFFFF0u), "scissor: y 16, h 0xFFFFFFF0 (sum wraps) taken");
	begin(&cb);
	check(!ariel_cmd_set_scissor(&cb, 100, 0, 16285, 1), "scissor: x + w = 16385 taken");
}

static uint8_t g_scratch[4096];

static void frame_alloc(void)
{
	struct ariel_frame f;
	memset(&f, 0, sizeof f);
	f.scratch = (struct ariel_alloc){ .va = 0x400000, .cpu = g_scratch, .size = sizeof g_scratch };
	struct ariel_alloc a;
	f.scratch_head = 16;
	check(!ariel_frame_alloc(&f, UINT64_MAX - 8, 16, &a), "frame_alloc: 16 + (2^64 - 9) (off + size wraps to 7) taken");
	f.scratch_head = (1ull << 63) + 1;
	check(!ariel_frame_alloc(&f, 16, 1ull << 63, &a), "frame_alloc: an align of 2^63 (the align-up wraps to 0) taken");
	f.scratch_head = 0;
	check(ariel_frame_alloc(&f, sizeof g_scratch, 16, &a) && a.size == sizeof g_scratch,
	      "frame_alloc: the whole scratch refused");
	check(!ariel_frame_alloc(&f, 1, 1, &a), "frame_alloc: one byte past a full scratch taken");
}

static void fill_dw(void)
{
	const unsigned per = 1 + DMA_DATA_BODY_DW;
	check(ariel_pm4_fill_dw(DMA_DATA_CHUNK_BYTES) == per, "fill_dw: one chunk is not %u dwords", per);
	check(ariel_pm4_fill_dw(DMA_DATA_CHUNK_BYTES + 4) == 2 * per, "fill_dw: a chunk and 4 bytes is not two packets");
	const uint64_t wrap = ((1ull << 32) + 1) * DMA_DATA_CHUNK_BYTES;      /* 2^32 + 1 chunks */
	check(ariel_pm4_fill_dw(wrap) == UINT_MAX, "fill_dw: 2^32 + 1 chunks give %u dwords (wrapped)",
	      ariel_pm4_fill_dw(wrap));
}

static void sh_regs(void)
{
	struct ariel_cmdbuf cb;
	const uint32_t v[2] = { 1, 2 };
	begin(&cb);
	check(ariel_cmd_set_sh_regs(&cb, 0xBFFC, v, 1), "set_sh_regs: the SH range's last register refused");
	begin(&cb);
	check(!ariel_cmd_set_sh_regs(&cb, 0xBFFC, v, 2), "set_sh_regs: a run past 0xC000 (the uconfig range) taken");
	begin(&cb);
	check(!ariel_cmd_set_sh_regs(&cb, 0xC000, v, 1), "set_sh_regs: 0xC000 (not an SH register) taken");
}

static const struct ariel_cs k_cs = {
	.va = 0xffff800012345600ull,        /* a va32 heap's canonical address (heap.h) */
	.rsrc1 = 0, .rsrc2 = 0, .num_se = 2, .cu_mask = 0xFFFF,
	.user_sgprs = 2, .block = { 64, 1, 1 }, .wave32 = true,
	.abi = { .num_user = 1, .user = { { .kind = ARIEL_CS_USER_KERNARG_PTR, .sgpr = 0 } },
		 .arg_bytes = 16, .arg_align = 16 },
};

static void pgm_hi(void)
{
	struct ariel_cmdbuf cb;
	begin(&cb);
	const uint32_t user[2] = { 0, 0 };
	check(ariel_cmd_dispatch(&cb, &k_cs, user, 1, 1, 1), "dispatch: refused");
	int at = -1;
	for (unsigned i = 0; i + 3 < cb.cdw; i++)
		if (g_ib[i] == PM4_PKT3(PM4_OP_SET_SH_REG, 2) && g_ib[i + 1] == (R_COMPUTE_PGM_LO - ARIEL_SH_REG_BASE) >> 2)
			at = (int)i;
	check(at >= 0, "dispatch: no SET_SH_REG of COMPUTE_PGM_LO/HI");
	if (at >= 0) {
		check(g_ib[at + 2] == (uint32_t)(k_cs.va >> 8), "dispatch: PGM_LO 0x%08x", g_ib[at + 2]);
		check(g_ib[at + 3] == 0x80, "dispatch: PGM_HI 0x%08x, DATA[7:0] only is 0x80", g_ib[at + 3]);
	}
}

static void null_args(void)
{
	pid_t pid = fork();
	if (pid == 0) {
		struct ariel_frame f;
		memset(&f, 0, sizeof f);
		f.scratch = (struct ariel_alloc){ .va = 0x400000, .cpu = g_scratch, .size = sizeof g_scratch };
		struct ariel_alloc m = { .va = 0x200000, .cpu = g_ib, .size = sizeof g_ib };
		ariel_cmd_begin(&f.cb, &m);
		_exit(ariel_frame_dispatch(&f, &k_cs, NULL, 16, 1, 1, 1) ? 1 : 0);
	}
	int st = 0;
	waitpid(pid, &st, 0);
	check(WIFEXITED(st) && WEXITSTATUS(st) == 0, "frame_dispatch: NULL args with arg_bytes 16 %s",
	      WIFSIGNALED(st) ? "crashed" : "taken");
	struct ariel_frame f;
	memset(&f, 0, sizeof f);
	f.scratch = (struct ariel_alloc){ .va = 0x400000, .cpu = g_scratch, .size = sizeof g_scratch };
	begin(&f.cb);
	const uint8_t args[16] = { 1 };
	check(ariel_frame_dispatch(&f, &k_cs, args, 16, 1, 1, 1), "frame_dispatch: a 16-byte block refused");
}

int main(void)
{
	scissor();
	frame_alloc();
	fill_dw();
	sh_regs();
	pgm_hi();
	null_args();
	if (g_fail) {
		printf("[sdk_bounds_test] %u of %u checks failed\n", g_fail, g_checks);
		return 3;
	}
	printf("[ok] sdk_bounds_test: scissor, frame scratch, fill count, SH range, PGM_HI, NULL block; "
	       "%u checks\n", g_checks);
	return 0;
}
