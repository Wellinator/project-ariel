// SPDX-License-Identifier: MIT
/*
 * Project Ariel - a diagnosis of sceAgcDriverSubmitDcb, not the console's way: the title's command
 * buffers and the memory they point the GPU at, written to files for an offline reading (what a
 * title draws into its display buffers; docs/BOARD-FACTS/scanout-formats.md "Title B flips black buffers").
 *
 * ARIEL_SUBMIT_DUMP=<dir> turns it on; ARIEL_SUBMIT_DUMP_AT=<n>,<n>... names the submissions
 * (1-based, in the order the title made them; default 1,2,3,64,512, none when the next is set);
 * ARIEL_SUBMIT_DUMP_SECONDS=<s>,<s>... names them by time instead: the two made first at or after
 * each second since the start (a scene reached by playing, at no known submission number; the
 * same seconds as ARIEL_FRAME_DUMP_AT put a frame of that scene next to them). For submission n, once the
 * walk has checked it (agc_submit.c), it writes into <dir>:
 *   dcb-<n>.bin        the buffer's dwords as the title handed them over
 *   dcb-<n>.txt        what else was written, one line each (format below)
 *   dcb-<n>-<va>.bin   the memory at va, as the CPU sees it at the submission
 * The memory written: each LOAD_*_REG_INDEX's (offset, value) array; each 64-bit value a
 * SET_SH_REG or a LOAD_SH_REG_INDEX array writes in two consecutive SH registers (the user data's
 * pointers among them) that is GPU-visible over 64 bytes, 512 bytes of it (or 64); the code of each
 * program a draw or dispatch runs (its PGM_LO / PGM_HI, as agc_submit.c reads them), up to the
 * first s_endpgm (SOPP opcode 1: 0xbf810000, LLVM AMDGPU SOPPInstructions.td) that no forward
 * branch before it jumps past, or 64 KiB; each
 * DRAW_INDEX_2's index buffer. The lines of dcb-<n>.txt:
 *   load <ctx|sh|uc> <dword> <va> <pairs>     an array read by LOAD_*_REG_INDEX
 *   ptr <reg> <dword> <va> <bytes>            a pointer pair in SH regs reg, reg + 4
 *   code <reg> <dword> <va> <bytes>           a program (reg = its PGM_LO)
 *   index <dword> <va> <bytes>                a DRAW_INDEX_2's indices
 *   range <va> <bytes>                        one of ARIEL_SUBMIT_DUMP_VA=<va>:<bytes>,... (hex)
 * Every va is written once per submission. Nothing here changes what is submitted.
 * The stop dump (below, ariel_agc_stop_dump, always on) writes the buffers pending at a cut or fence
 * stop in the same format to a persistent folder.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "agc_private.h"
#include "build_stamp.h"
#include "mem_peek.h"
#include "process.h"

/* title B's menu already points at 256 ranges in one submission (7401 dwords, run
 * 20261110-200312-system): the limit is 1024, and the ranges past it are counted and said */
#define DUMP_MAX_VA 1024

struct dump {
	const char *dir;
	unsigned n;
	FILE *txt;
	uint64_t done[DUMP_MAX_VA];
	unsigned ndone, over;
	uint32_t sh[0x400];
	uint8_t sh_set[0x400];
};

/* the memory at va into dcb-<n>-<va>.bin (once); 0, or -1 when it is not written */
static int mem(struct dump *d, uint64_t va, uint64_t bytes)
{
	for (unsigned k = 0; k < d->ndone; k++)
		if (d->done[k] == va)
			return 0;
	if (!bytes || !ariel_gpu_range(va, bytes))
		return -1;
	if (d->ndone == DUMP_MAX_VA) {
		d->over++;
		return -1;
	}
	d->done[d->ndone++] = va;
	char path[512];
	snprintf(path, sizeof path, "%s/dcb-%u-%" PRIx64 ".bin", d->dir, d->n, va);
	FILE *f = fopen(path, "wb");
	if (!f)
		return -1;
	fwrite((const void *)(uintptr_t)va, 1, (size_t)bytes, f);
	fclose(f);
	return 0;
}

/* a 64-bit value in SH registers off, off + 1: a pointer when the GPU can read 64 bytes there */
static void ptr(struct dump *d, uint32_t off, uint32_t at, uint32_t lo, uint32_t hi)
{
	uint64_t va = (uint64_t)lo | (uint64_t)hi << 32;
	if (!va || !ariel_gpu_range(va, 64))
		return;
	uint64_t bytes = ariel_gpu_range(va, 512) ? 512 : 64;
	if (!mem(d, va, bytes))
		fprintf(d->txt, "ptr %#x %u %#" PRIx64 " %" PRIu64 "\n", 0xb000u + off * 4u, at, va, bytes);
}

static void sh_wrote(struct dump *d, uint32_t off, uint32_t value)
{
	if (off < 0x400u)
		d->sh[off] = value, d->sh_set[off] = 1;
}

/* SPI_SHADER_PGM_LO_PS .. _LS and COMPUTE_PGM_LO (agc_submit.c k_pgm_lo) */
static const uint32_t k_lo[] = { 0x8, 0x48, 0x88, 0xc8, 0x108, 0x148, 0x20c };

static void code(struct dump *d, uint32_t at, bool compute)
{
	for (unsigned k = 0; k < sizeof k_lo / sizeof k_lo[0]; k++) {
		uint32_t lo = k_lo[k];
		if ((lo == 0x20c) != compute || !d->sh_set[lo])
			continue;
		uint64_t va = (uint64_t)d->sh[lo] << 8 | (d->sh_set[lo + 1] ? (uint64_t)d->sh[lo + 1] << 40 : 0);
		if (!ariel_gpu_range(va, 4))
			continue;
		/* The program ends at the first s_endpgm no forward branch jumps past: LLVM puts a pixel
		 * shader's early-exit block (the null export of a wave with no lane left) AFTER the main
		 * s_endpgm (SILateBranchLowering.cpp), so a dump cut at the first one hides it (title H,
		 * 2026-11-15). SOPP words are 0xbf8xxxxx with the opcode in bits [22:16]: 0x01 s_endpgm,
		 * 0x02 s_branch, 0x04..0x09 s_cbranch_scc0/scc1/vccz/vccnz/execz/execnz, simm16 in dwords
		 * from the next word (ACO aco_opcodes.py, LLVM SOPPInstructions.td). A literal of a 64-bit
		 * instruction that looks like a branch can only lengthen the dump. */
		uint64_t bytes = 0, reach = 0;
		while (bytes < 0x10000u && ariel_gpu_range(va + bytes, 4)) {
			uint32_t w = *(const uint32_t *)(uintptr_t)(va + bytes);
			bytes += 4;
			if ((w & 0xff800000u) != 0xbf800000u)
				continue;
			unsigned op = (w >> 16) & 0x7fu;
			if (op == 1 && bytes > reach)
				break;
			if (op == 2 || (op >= 4 && op <= 9)) {
				int64_t target = (int64_t)bytes + (int64_t)(int16_t)(w & 0xffffu) * 4;
				if (target > (int64_t)reach)
					reach = (uint64_t)target;
			}
		}
		if (!mem(d, va, bytes))
			fprintf(d->txt, "code %#x %u %#" PRIx64 " %" PRIu64 "\n", 0xb000u + lo * 4u, at, va, bytes);
	}
}

/* ARIEL_SUBMIT_DUMP_SECONDS=<s>,<s>...: at each of these seconds since the start, the next
 * DUMP_PER_SECOND submissions (one per flip in title B: two frames in a row, what a picture that
 * changes from frame to frame needs). A second already passed while a pair is written, or two
 * seconds passed between submissions, start one pair, not one each. */
#define DUMP_PER_SECOND 2u
#define DUMP_SECONDS_MAX 16
static unsigned g_sec_next, g_sec_left;

static bool chosen_at_time(uint64_t ms)
{
	const char *s = getenv("ARIEL_SUBMIT_DUMP_SECONDS");
	unsigned at[DUMP_SECONDS_MAX], nat = 0;
	while (s && *s && nat < DUMP_SECONDS_MAX) {
		char *end;
		unsigned long v = strtoul(s, &end, 10);
		if (end == s)
			break;
		at[nat++] = (unsigned)v;
		if (*end != ',')
			break;
		s = end + 1;
	}
	bool due = false;
	while (g_sec_next < nat && ms >= (uint64_t)at[g_sec_next] * 1000u) {
		g_sec_next++;
		due = true;
	}
	if (due && !g_sec_left)
		g_sec_left = DUMP_PER_SECOND;
	if (!g_sec_left)
		return false;
	g_sec_left--;
	return true;
}

static bool chosen(unsigned n)
{
	const char *s = getenv("ARIEL_SUBMIT_DUMP_AT");
	if (!s || !*s)                  /* with ARIEL_SUBMIT_DUMP_SECONDS, only the seconds */
		s = getenv("ARIEL_SUBMIT_DUMP_SECONDS") ? "" : "1,2,3,64,512";
	while (*s) {
		char *end;
		unsigned long v = strtoul(s, &end, 10);
		if (end == s)
			return false;
		if (v == n)
			return true;
		s = *end == ',' ? end + 1 : end;
		if (*end && *end != ',')
			return false;
	}
	return false;
}

static uint64_t g_t0_ns;

static uint64_t mono_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

/* the start, as videoout.c's frame dump counts it (a constructor there too): frames.txt's ms and
 * the submissions' ms below are on one clock, a few ms apart at most */
__attribute__((constructor)) static void dump_start(void)
{
	g_t0_ns = mono_ns();
}

int ariel_agc_dump(unsigned n, const uint32_t *p, uint32_t dw)
{
	return ariel_agc_dump_at(n, p, dw, (mono_ns() - g_t0_ns) / 1000000u);
}

/* submission n (1-based), made ms after the start, already walked and checked: written when
 * ARIEL_SUBMIT_DUMP asks for it; 1 written, 0 not asked, -1 a file could not be written */
int ariel_agc_dump_at(unsigned n, const uint32_t *p, uint32_t dw, uint64_t ms)
{
	const char *dir = getenv("ARIEL_SUBMIT_DUMP");
	if (!dir || !*dir)
		return 0;
	bool by_number = chosen(n), by_time = chosen_at_time(ms);
	if (!by_number && !by_time)
		return 0;
	static struct dump d;           /* the title's submissions come one at a time here: not shared */
	memset(&d, 0, sizeof d);
	d.dir = dir;
	d.n = n;
	char path[512];
	snprintf(path, sizeof path, "%s/dcb-%u.bin", dir, n);
	FILE *f = fopen(path, "wb");
	if (!f) {
		printf("[agcdriver] dump: %s: %s\n", path, strerror(errno));
		return -1;
	}
	fwrite(p, 4, dw, f);
	fclose(f);
	snprintf(path, sizeof path, "%s/dcb-%u.txt", dir, n);
	if (!(d.txt = fopen(path, "w"))) {
		printf("[agcdriver] dump: %s: %s\n", path, strerror(errno));
		return -1;
	}
	for (uint32_t i = 0; i < dw;) {
		const uint32_t *w = p + i;
		uint32_t h = w[0];
		if (h == 0xffff1000u || h >> 30 != 3u) {        /* the NOP pad (agc_submit.c NOP_PAD): one dword */
			i++;
			continue;
		}
		uint32_t len = ((h >> 16) & 0x3fffu) + 2u, op = (h >> 8) & 0xffu;
		if (len > dw - i)
			break;
		switch (op) {
		case 0x63u:                     /* LOAD_SH_REG_INDEX */
		case 0x64u:                     /* LOAD_UCONFIG_REG_INDEX */
		case 0x9fu: {                   /* LOAD_CONTEXT_REG_INDEX */
			uint64_t va = (uint64_t)(w[1] & ~3u) | (uint64_t)w[2] << 32;
			uint32_t pairs = w[4] & 0x3fffu;
			if (!pairs || mem(&d, va, (uint64_t)pairs * 8u))
				break;
			fprintf(d.txt, "load %s %u %#" PRIx64 " %u\n", op == 0x63u ? "sh" : op == 0x64u ? "uc" : "ctx", i,
				va, pairs);
			if (op != 0x63u)
				break;
			const uint32_t *v = (const uint32_t *)(uintptr_t)va;
			for (uint32_t k = 0; k < pairs; k++) {
				sh_wrote(&d, v[2 * k], v[2 * k + 1]);
				if (k + 1 < pairs && v[2 * k + 2] == v[2 * k] + 1u)
					ptr(&d, v[2 * k], i, v[2 * k + 1], v[2 * k + 3]);
			}
			break;
		}
		case 0x76u:                     /* SET_SH_REG */
			for (uint32_t k = 0; k + 2u < len; k++) {
				sh_wrote(&d, (w[1] & 0xffffu) + k, w[2 + k]);
				if (k + 3u < len)
					ptr(&d, (w[1] & 0xffffu) + k, i, w[2 + k], w[3 + k]);
			}
			break;
		case 0x27u:                     /* DRAW_INDEX_2: max, base lo, base hi, count */
			code(&d, i, false);
			if (len == 6u) {        /* the index size is not followed here: 32-bit, else 16-bit */
				uint64_t va = (uint64_t)w[2] | (uint64_t)w[3] << 32, bytes = (uint64_t)w[4] * 4u;
				if (mem(&d, va, bytes))
					bytes /= 2u;
				if (bytes && !mem(&d, va, bytes))
					fprintf(d.txt, "index %u %#" PRIx64 " %" PRIu64 "\n", i, va, bytes);
			}
			break;
		case 0x2du:                     /* DRAW_INDEX_AUTO and the indirect draws */
		case 0x24u: case 0x25u: case 0x2cu: case 0x35u: case 0x38u: case 0x3au:
			code(&d, i, false);
			break;
		case 0x15u:                     /* DISPATCH_DIRECT, DISPATCH_INDIRECT */
		case 0x16u:
			code(&d, i, true);
			break;
		}
		i += len;
	}
	/* ARIEL_SUBMIT_DUMP_VA=<va>:<bytes>,... (hex): ranges a first reading named (a vertex buffer,
	 * a constant buffer, a texture), written with every chosen submission */
	for (const char *s = getenv("ARIEL_SUBMIT_DUMP_VA"); s && *s;) {
		char *end;
		uint64_t va = strtoull(s, &end, 16), bytes = 0;
		if (*end == ':')
			bytes = strtoull(end + 1, &end, 16);
		if (bytes && !mem(&d, va, bytes))
			fprintf(d.txt, "range %#" PRIx64 " %" PRIu64 "\n", va, bytes);
		else if (bytes)
			fprintf(d.txt, "range %#" PRIx64 " %" PRIu64 " not GPU-visible, not written\n", va, bytes);
		if (*end != ',')
			break;
		s = end + 1;
	}
	fclose(d.txt);
	printf("[agcdriver] dump: submission %u (%u dwords, at %" PRIu64 " ms) and %u memory range(s) written to "
	       "%s\n", n, dw, ms, d.ndone, dir);
	if (d.over)
		printf("[agcdriver] dump: submission %u: %u more range(s) past the limit of %u, not written\n", n,
		       d.over, DUMP_MAX_VA);
	return 1;
}

/* ------------------------------------------------------------ the stop dump */

/*
 * Always on, no environment variable (a title the launcher starts gets none): when a buffer does
 * not reach a cut, or its fence does not signal, in 2 s (agc_submit.c, the cut and fence stops),
 * the buffers still pending are written to a folder on persistent storage before the teardown, so
 * a GPU freeze after the stop (title F's buffer #894, 2026-12-10: the kernel's ring reset failed,
 * a MODE1 reset froze the board about 10 s later and /tmp and /run, tmpfs, were lost) does not
 * lose them. In the folder, in ARIEL_SUBMIT_DUMP's format (above; a buffer's name <n> is its
 * serial on the graphics queue, q<queue>-<serial> on a compute queue):
 *   stop.txt           the index: why; on its second line the commits the run comes from
 *                      (build_stamp.h: "image <c>, ariel-run <r>", as ariel-run's log's first line);
 *                      every pending buffer (queue, serial, address, dwords, state, its waits and
 *                      writes with the value there now), each file, what was skipped
 *   dcb-<n>.bin        the buffer's dwords as the title handed them over
 *   dcb-<n>.txt        its lines (above), and one per jump it makes:
 *                        ib <dword> <va> <bytes> call|chain [in <va>]   (the target in dcb-<n>-<va>.bin)
 *   dcb-<n>-<va>.bin   a jump target, and for the stopped buffer only the programs its draws and
 *                      dispatches point at (code lines, the rule above), the register arrays its
 *                      LOAD_*_REG_INDEX read (load lines) and its window's indirect arguments (args
 *                      lines, "The stopped window first" below); "in <va>" names the jump target a packet
 *                      lies in. As mem() above: each va written once per buffer, a line per packet.
 * The jumps are followed as the CP runs them and as agc_submit.c walk() follows them:
 * INDIRECT_BUFFER of 4 dwords, the target at dwords 1-2, IB_SIZE [19:0] and CHAIN [20] of dword 3
 * (Mesa 26.2.6 build/src/amd/common/amdgfxregs.h:403-408, R_3F3_IB_CONTROL, S_3F3_IB_SIZE,
 * S_3F3_CHAIN). A call runs the target one level deeper, then the rest (at most SD_DEPTH = 8 nested
 * calls, walk's JUMP_DEPTH); a chain replaces the rest at the same level (not a level deeper); all
 * the jumps of one buffer follow at most SD_BUDGET dwords (walk's JUMP_BUDGET, 2^20: a loop ends).
 * Bounds, each skip said in stop.txt and on a line: SD_BYTES in all (16 MiB: the system root's
 * data partition is a USB stick, whose write speed bounds the fsyncs), SD_NS of time (2.5 s), SD_BUFS
 * buffers, SD_IBS jump targets, SD_PROGS programs of at most 64 KiB and SD_LOADS register arrays
 * per buffer. The time is checked before each SD_CHUNK (1 MiB) of a file, each chunk fsynced as it
 * is written (the window's files excepted: one syncfs after the window, below): past SD_NS no chunk
 * more (the file kept short, said); the worst case is SD_NS, then the window's one syncfs, not
 * bounded (up to SD_BYTES in the page cache, and whatever else is dirty on that file system), one
 * chunk's write and fsync, and the fsyncs of the small text files after it (not measured on the
 * board). The stop comes 2 s after the last progress, the stop's settle takes up to 3 s, the
 * kernel's job timeout is about 10 s after the submission.
 * The stopped window first (title F's buffer #7273, 2026-12-11: the dump took 5.8 s on the
 * pendrive, about 37 ms a file, and the 260 files past the time bound were the buffer's end, where
 * it stopped, files being written in the buffer's order). Once the stopped buffer's dwords are
 * written, its window's programs and indirect arguments are written before the walk below writes
 * anything else, under the same bounds. The window, in dwords of the buffer handed over (sd_window):
 *   from S, the last wait of the stopped buffer that holds now (sd_holds on the value read now; a
 *   wait whose dword in the buffer is a WAIT_REG_MEM / WAIT_REG_MEM64 on its address: one at that
 *   dword of a jump target is not this buffer's position and is not taken),
 *   to E, the first RELEASE_MEM after S whose label has not landed (its last write's value known,
 *   the value read now differs; its dword in the buffer a RELEASE_MEM),
 *   both bounds included. S and E are only taken from the buffer's own dwords: a wait or
 *   RELEASE_MEM inside a jump target never bounds the window (such a stop gets the fallback); a
 *   draw or dispatch inside a target counts at the dword of the jump that reached it.
 * Without S the window is the SD_WINDOW_DW dwords before E (or before the end); without E it runs
 * to the buffer's end; stop.txt says which ("window ..." line), the fallback named as one.
 * Narrowed first: with E, M is the last RELEASE_MEM of the buffer's own dwords inside the window,
 * before E, whose label has landed (its value known, the value read now equal). The window pass
 * runs from M to E first, then again from the window's start (a program written in the first pass
 * is "again" in the second); stop.txt's "window dwords M-E first" line says so. A landed label
 * says the CP passed that packet and its event happened; for an event that waits on one shader
 * kind only it does not prove every earlier draw or dispatch finished, so the rest of the window
 * still follows (title F's #1115, 2026-12-18: the time bound passed on 18066-21034, which had
 * finished, before the dispatches of 21034-21634). The
 * window's files: each program a draw or dispatch in the window runs (those in effect at its first
 * one included), each program register set or loaded in the window (written when it is complete:
 * at the next draw or dispatch, when the same register is written again, or at the window's end),
 * and each indirect draw's or dispatch's arguments ("args" lines, below), at SET_BASE's address
 * (agc_submit.c OP_SET_BASE: dwords 2-3, the low 3 bits clear; the CP keeps one per SHADER_TYPE,
 * header bit 1: a dispatch reads the compute-type one, board run 20261218-165803-compute-setbase;
 * a draw the graphics-type one, implied by that run, not measured) plus the packet's dword 1
 * (the compute engine's 4-dword DISPATCH_INDIRECT: the address in dwords 1-2), 12 bytes for
 * DISPATCH_INDIRECT, 16 for DRAW_INDIRECT, 20 for DRAW_INDEX_INDIRECT (VkDispatchIndirectCommand,
 * VkDrawIndirectCommand, VkDrawIndexedIndirectCommand, as agc_submit.c tess_read_now reads them);
 * for the _MULTI forms the stride (dword 8) times the count (dword 5, the maximum) less one, plus a
 * record, at most SD_PROG_MAX. stop.txt marks their "file" lines " window", dcb-<n>.txt their lines.
 *   args <dword> <va> <bytes> [in <va>] window    an indirect packet's arguments
 * A va counts as written only once its file is: a later mention says "again" only then; a file
 * not written is said on each mention as "<kind> ... skipped: <why>" (not tried again: the bound or
 * error that refused it still holds).
 * The window's files are not fsynced one by one: one syncfs of the folder's file system after the
 * window passes (title F's #34086, 2026-12-18: 12 of the window's ~27 programs were written in the
 * 2.5 s bound, about 180 ms a file on the pendrive, each fsynced; the fsync's share of that not
 * measured). A board frozen before that syncfs may lose them; a failed syncfs is said in stop.txt;
 * the files after the window are fsynced as before.
 * Every read of the title's memory goes through a staging memfd: pwrite from the title's address
 * answers EFAULT (or a short count) for an address no longer mapped, never a fault in the stop
 * (Linux copy_from_user; a direct read is AGC_STOPDUMP_MUTATION 2, the tests' control).
 * Where: <root>/system_data/priv/ariel/stop-dumps/<pid>-<UTC time>/, <root> the system root
 * (kernel_file.c ariel_root: "/" on ArielOS, where /system_data is the data partition's
 * system_data/, ext4, persistent; /mnt/ext1, the game SSD, is read only outside ariel_copy's
 * write window, os/README/storage.md); else /tmp/ariel-stop-dumps/<pid>-<time>/. Every folder of
 * the path is opened from / with O_NOFOLLOW (a symbolic link anywhere refuses the path), the
 * missing ones made 0700; each file new in the new folder (O_EXCL | O_NOFOLLOW, 0600, nothing
 * removed first), written, fsynced and closed checked; the folders fsynced. Once per process: a
 * second stop waits for the first one's dump (at most SD_NS + 1 s), then goes on (the tests' controls:
 * AGC_STOPDUMP_MUTATION 5 does not look at the bound between chunks, 6 does not wait).
 * The descriptors held while it runs (the folder, stop.txt, the memfd, a file being written) are
 * host descriptors in the title's own descriptor space (kernel_file.c; mem_peek.h says the same of
 * its reads): a title thread's double close in that window could close one; the write then fails
 * and is said as a skip. Each data file is closed as soon as it is written.
 */
#define SD_BYTES        (16ull << 20)
#define SD_NS           2500000000ull
#define SD_CHUNK        (1u << 20)
#define SD_BUFS         32u
#define SD_IBS          64u
#define SD_DEPTH        8u
#define SD_BUDGET       (1u << 20)
#define SD_PROGS        128u
#define SD_LOADS        256u
#define SD_ARGS         64u
#define SD_VAS          (SD_IBS + SD_PROGS + SD_LOADS + SD_ARGS)
#define SD_PROG_MAX     0x10000u
#define SD_WINDOW_DW    2048u           /* the fallback window (a choice, not a measure: #7273's was 589) */

const char *ariel_root(void) __attribute__((weak));
const char *ariel_title_id(void) __attribute__((weak));
void ariel_root_own_fd(int fd) __attribute__((weak));

static const char *g_sd_base, *g_sd_fallback;
static char g_sd_last[512];
static uint32_t g_sd_state;             /* 0 none, 1 a dump running, 2 finished */
static uint64_t g_sd_ns = SD_NS;        /* the time bound (the host tests give more: a loaded host's fsync) */
static void (*g_sd_hook)(int point, size_t done, size_t n);     /* the host tests' only (NULL on the board) */

void ariel_agc_stop_dump_hook(void (*fn)(int point, size_t done, size_t n))
{
	g_sd_hook = fn;
}

void ariel_agc_stop_dump_bound(uint64_t ns)
{
	g_sd_ns = ns ? ns : SD_NS;
}

static const char *g_sd_stamp_image = ARIEL_STAMP_IMAGE;   /* the host tests point it at a file of theirs */

void ariel_agc_stop_dump_stamp(const char *image)
{
	g_sd_stamp_image = image ? image : ARIEL_STAMP_IMAGE;
}

void ariel_agc_stop_dump_where(const char *base, const char *fallback)
{
	g_sd_base = base, g_sd_fallback = fallback;
	__atomic_store_n(&g_sd_state, 0u, __ATOMIC_SEQ_CST);
	g_sd_last[0] = 0;
}

const char *ariel_agc_stop_dump_last(void)
{
	return g_sd_last;
}

struct sd {
	int dir, idx, mfd;
	uint64_t t0, bytes;
	unsigned files, skipped;
	/* the buffer being written */
	char tag[24];
	int txt;
	bool progs;
	struct {                        /* the vas met for this buffer (files dcb-<n>-<va>.bin) */
		uint64_t va;
		char why[128];          /* "": written; else why it was not (put_why) */
	} done[SD_VAS];
	unsigned ndone, nib, nprog, nload, nargs, ib_over, prog_over, load_over, args_over;
	uint32_t followed;              /* dwords followed through jumps (SD_BUDGET) */
	bool budget_said;
	uint32_t sh[0x400];
	uint8_t sh_set[0x400];
	char put_why[128];              /* why the last put() wrote nothing */
	/* the window pass (sd_window): its bounds in the buffer's dwords, the packet's position there
	 * (top: the dword of the jump a target was reached by), SET_BASE's address, and per program
	 * register (k_lo's order) one set in the window not yet written: the LO / HI bits seen */
	bool window, inw, past;
	uint32_t win_lo, win_hi, top;
	uint64_t ibase[2];              /* SET_BASE base index 1 per SHADER_TYPE: [0] graphics, [1] compute */
	uint8_t pend[7];
	uint32_t pend_at[7];
	uint64_t pend_in[7];
};

static void own(int fd)
{
	if (ariel_root_own_fd)
		ariel_root_own_fd(fd);
}

/* n bytes of the title's memory at va into dst through the staging memfd: the bytes read (fewer
 * where the mapping ends) */
static size_t grab(struct sd *s, void *dst, uint64_t va, size_t n)
{
#if AGC_STOPDUMP_MUTATION == 2          /* control (make check, m30): direct reads, as code() above */
	size_t k = 0;
	for (; k + 4u <= n && ariel_gpu_range(va + k, 4); k += 4u)
		memcpy((char *)dst + k, (const void *)(uintptr_t)(va + k), 4);
	return k;
#else
	size_t got = 0;
	while (got < n) {
		ssize_t w = pwrite(s->mfd, (const void *)(uintptr_t)(va + got), n - got, (off_t)got);
		if (w > 0)
			got += (size_t)w;
		else if (w < 0 && errno == EINTR)
			continue;
		else
			break;
	}
	size_t back = 0;
	while (back < got) {
		ssize_t r = pread(s->mfd, (char *)dst + back, got - back, (off_t)back);
		if (r > 0)
			back += (size_t)r;
		else if (r < 0 && errno == EINTR)
			continue;
		else
			break;
	}
	return back;
#endif
}

static uint64_t sd_ns(const struct sd *s)
{
	return mono_ns() - s->t0;
}

static void skip(struct sd *s, const char *what, const char *why)
{
	s->skipped++;
	dprintf(s->idx, "skipped %s: %s\n", what, why);
	printf("[stopdump] skipped %s: %s\n", what, why);
}

/* va's entry among those met for this buffer, or -1 */
static int sd_find(const struct sd *s, uint64_t va)
{
	for (unsigned k = 0; k < s->ndone; k++)
		if (s->done[k].va == va)
			return (int)k;
	return -1;
}

/* va recorded once its file is written (why NULL) or refused (why said); room checked by the
 * callers (sd_room) before they try */
static void sd_mark(struct sd *s, uint64_t va, const char *why)
{
	if (s->ndone == SD_VAS)
		return;
	s->done[s->ndone].va = va;
	snprintf(s->done[s->ndone].why, sizeof s->done[0].why, "%s", why ? why : "");
	s->ndone++;
}

static bool sd_room(const struct sd *s)
{
	return s->ndone < SD_VAS;
}

/* a later mention of entry k: " again" (its file written) or " skipped<where>: <why>" */
static void sd_again(const struct sd *s, int k, const char *where, char *buf, size_t n)
{
	if (!s->done[k].why[0])
		snprintf(buf, n, " again%s%s", where, s->window ? " window" : "");
	else
		snprintf(buf, n, " skipped%s%s: %s", where, s->window ? " window" : "", s->done[k].why);
}

/* a new file `name` in the folder holding n bytes of data, SD_CHUNK at a time, each fsynced, no
 * chunk past the time bound: 0 written (perhaps short, said), -1 not (said) */
static int put(struct sd *s, const char *name, const void *data, size_t n)
{
	char why[128];
	if (sd_ns(s) > g_sd_ns) {
		snprintf(why, sizeof why, "past the time bound (%.1f s)", g_sd_ns / 1e9);
		skip(s, name, why);
		snprintf(s->put_why, sizeof s->put_why, "%s", why);
		return -1;
	}
	if (s->bytes + n > SD_BYTES) {
		snprintf(why, sizeof why, "%zu bytes past the bound of %llu in all", n, (unsigned long long)SD_BYTES);
		skip(s, name, why);
		snprintf(s->put_why, sizeof s->put_why, "%s", why);
		return -1;
	}
	/* the folder is new and ours: O_EXCL refuses anything already there */
	int fd = openat(s->dir, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
	int err = fd < 0 ? errno : 0;
	const char *b = data;
	size_t left = n;
	bool late = false;
	if (fd >= 0)
		own(fd);
	while (fd >= 0 && left && !err) {
#if AGC_STOPDUMP_MUTATION != 5          /* control (make check, m33): the bound not looked at between chunks */
		if (left < n && sd_ns(s) > g_sd_ns) {
			late = true;
			break;
		}
#endif
		size_t chunk = left < SD_CHUNK ? left : SD_CHUNK, done = 0;
		while (done < chunk && !err) {
			errno = 0;
			ssize_t w = write(fd, b + done, chunk - done);
			if (w > 0)
				done += (size_t)w;
			else if (w < 0 && errno == EINTR)
				continue;
			else
				err = errno ? errno : EIO;
		}
#if AGC_STOPDUMP_MUTATION != 10         /* control (make check, m44): the window's files fsynced one by one */
		if (!s->window) {
#else
		{
#endif
			if (!err && fsync(fd))
				err = errno;
			if (g_sd_hook && !err)
				g_sd_hook(AGC_SD_HOOK_SYNC, 0, 0);
		}
		b += done, left -= done;
		if (g_sd_hook && !err)
			g_sd_hook(AGC_SD_HOOK_CHUNK, n - left, n);
	}
	if (fd >= 0 && close(fd) && !err)
		err = errno;
	if (err) {
		skip(s, name, strerror(err));
		snprintf(s->put_why, sizeof s->put_why, "%s", strerror(err));
		return -1;
	}
	size_t wrote = n - left;
	s->bytes += wrote;
	s->files++;
	dprintf(s->idx, "file %s %zu%s\n", name, wrote, s->window ? " window" : "");
	printf("[stopdump] %s/%s (%zu bytes)\n", g_sd_last, name, wrote);
	if (late) {
		snprintf(why, sizeof why, "%zu of its %zu bytes written, the rest past the time bound", wrote, n);
		skip(s, name, why);
	}
	return 0;
}

/* `where`: " in <va>" for a packet inside a jump target, "" in the buffer handed over */
static void sd_where(char *buf, size_t n, uint64_t in)
{
	if (in)
		snprintf(buf, n, " in %#" PRIx64, in);
	else
		buf[0] = 0;
}

/* the program at SH register lo's address (the stopped buffer only): written once, to the first
 * s_endpgm no forward branch jumps past (the rule of code() above), at most 64 KiB */
static void sd_code(struct sd *s, uint32_t lo, uint32_t at, uint64_t in)
{
	if (!s->sh_set[lo])
		return;
	uint64_t va = (uint64_t)s->sh[lo] << 8 | (s->sh_set[lo + 1] ? (uint64_t)s->sh[lo + 1] << 40 : 0);
	char name[96], in_s[32], tail[192];
	sd_where(in_s, sizeof in_s, in);
	const char *win = s->window ? " window" : "";
	int was = sd_find(s, va);
	if (was >= 0) {
		sd_again(s, was, in_s, tail, sizeof tail);
		dprintf(s->txt, "code %#x %u %#" PRIx64 "%s\n", 0xb000u + lo * 4u, at, va, tail);
		return;
	}
	if (s->nprog == SD_PROGS || !sd_room(s)) {
		s->prog_over++;
		return;
	}
	s->nprog++;
	static uint32_t w[SD_PROG_MAX / 4];
	size_t got = grab(s, w, va, SD_PROG_MAX) / 4u;
	uint64_t words = 0, reach = 0;
	while (words < got) {
		uint32_t x = w[words++];
		if ((x & 0xff800000u) != 0xbf800000u)
			continue;
		unsigned op = (x >> 16) & 0x7fu;
		if (op == 1 && words * 4u > reach)
			break;
		if (op == 2 || (op >= 4 && op <= 9)) {
			int64_t target = (int64_t)words * 4 + (int64_t)(int16_t)(x & 0xffffu) * 4;
			if (target > (int64_t)reach)
				reach = (uint64_t)target;
		}
	}
	if (!words) {
		sd_mark(s, va, "not readable");
		dprintf(s->txt, "code %#x %u %#" PRIx64 " 0 not readable%s%s\n", 0xb000u + lo * 4u, at, va, in_s, win);
		return;
	}
	snprintf(name, sizeof name, "dcb-%s-%" PRIx64 ".bin", s->tag, va);
#if AGC_STOPDUMP_MUTATION == 8          /* control (make check, m39): marked written before the write */
	sd_mark(s, va, NULL);
	int r = put(s, name, w, (size_t)words * 4u);
#else
	int r = put(s, name, w, (size_t)words * 4u);
	sd_mark(s, va, r ? s->put_why : NULL);
#endif
	if (!r)
		dprintf(s->txt, "code %#x %u %#" PRIx64 " %" PRIu64 "%s%s\n", 0xb000u + lo * 4u, at, va, words * 4u, in_s,
			win);
	else
		dprintf(s->txt, "code %#x %u %#" PRIx64 " skipped%s%s: %s\n", 0xb000u + lo * 4u, at, va, in_s, win,
			s->put_why);
}

/* a jump's target: written once per buffer; its dwords in a new allocation (the caller frees it),
 * NULL when none is readable; the lines say what was done */
static uint32_t *sd_target(struct sd *s, const uint32_t *w, uint32_t at, uint64_t in, uint32_t *dw_out)
{
	uint64_t t = (uint64_t)(w[1] & ~3u) | (uint64_t)w[2] << 32;
	uint32_t size = w[3] & 0xfffffu;
	bool chain = (w[3] >> 20) & 1u;
	const char *how = chain ? "chain" : "call";
	char in_s[32], name[96];
	sd_where(in_s, sizeof in_s, in);
	*dw_out = 0;
	if (size > SD_BUDGET - s->followed) {
		if (!s->budget_said && !s->window)
			dprintf(s->idx, "buffer %s: the jump at dword %u%s not followed: more than %u dwords followed "
				"through jumps (a loop?)\n", s->tag, at, in_s, SD_BUDGET);
		s->budget_said = true;
		return NULL;
	}
	s->followed += size;
	uint32_t *b = size ? malloc((size_t)size * 4u) : NULL;
	size_t got = b ? grab(s, b, t, (size_t)size * 4u) : 0;
	got &= ~(size_t)3u;
	int was = sd_find(s, t);
	if (s->window)
		;                       /* the window pass reads it, the walk after it writes it */
	else if (was >= 0) {
		char tail[192];
		sd_again(s, was, in_s, tail, sizeof tail);
		dprintf(s->txt, "ib %u %#" PRIx64 " %zu %s%s\n", at, t, got, how, tail);
	} else {
		if (got < (size_t)size * 4u) {
			dprintf(s->txt, "ib %u %#" PRIx64 " %u %s%s: %zu bytes readable\n", at, t, size * 4u, how, in_s, got);
			dprintf(s->idx, "buffer %s: jump target %#" PRIx64 " (%u dwords, at dword %u%s): %zu of its bytes "
				"readable\n", s->tag, t, size, at, in_s, got);
		}
		int wrote = -1;
		if (s->nib == SD_IBS || !sd_room(s))
			s->ib_over++;
		else {
			s->nib++;
			snprintf(name, sizeof name, "dcb-%s-%" PRIx64 ".bin", s->tag, t);
			snprintf(s->put_why, sizeof s->put_why, "%s", got ? "not written" : "not readable");
#if AGC_STOPDUMP_MUTATION != 1          /* control (make check, m29): the jump target not written */
			wrote = got ? put(s, name, b, got) : -1;
#endif
			sd_mark(s, t, wrote ? s->put_why : NULL);
		}
		if (!wrote)
			dprintf(s->txt, "ib %u %#" PRIx64 " %zu %s%s\n", at, t, got, how, in_s);
		dprintf(s->idx, "buffer %s: jump at dword %u%s to %#" PRIx64 ", %u dwords, %s%s\n", s->tag, at, in_s, t,
			size, how, wrote ? " (not written)" : "");
	}
	if (!got) {
		free(b);
		return NULL;
	}
	*dw_out = (uint32_t)(got / 4u);
	return b;
}

/* a register array a LOAD_*_REG_INDEX reads (the stopped buffer only): a line per packet, the file
 * once per va; its SH pairs kept */
static void sd_code(struct sd *s, uint32_t lo, uint32_t at, uint64_t in);

/* SH register reg set to val by the packet at dword `at` (of `in`). In the window a program register
 * (k_lo's LO or HI) set there makes a program to write once it is complete: at the next draw or
 * dispatch of its kind, when the same register is set again (the one it held written first), or
 * at the window's end (sd_flush) */
static void sd_sh(struct sd *s, uint32_t reg, uint32_t val, uint32_t at, uint64_t in)
{
	if (reg >= 0x400u)
		return;
	for (unsigned k = 0; s->window && s->inw && k < sizeof k_lo / sizeof k_lo[0]; k++) {
		uint8_t bit = reg == k_lo[k] ? 1u : reg == k_lo[k] + 1u ? 2u : 0u;
		if (!bit)
			continue;
		if (s->pend[k] & bit) {
			sd_code(s, k_lo[k], s->pend_at[k], s->pend_in[k]);
			s->pend[k] = 0;
		}
		s->pend[k] |= bit;
		s->pend_at[k] = at, s->pend_in[k] = in;
	}
	s->sh[reg] = val, s->sh_set[reg] = 1;
}

/* the window's programs set and not yet written, of k_lo[first .. last - 1] */
__attribute__((unused)) static void sd_flush(struct sd *s, unsigned first, unsigned last)
{
	for (unsigned k = first; k < last; k++)
		if (s->pend[k]) {
			sd_code(s, k_lo[k], s->pend_at[k], s->pend_in[k]);
			s->pend[k] = 0;
		}
}

/* a register array a LOAD_*_REG_INDEX reads (the stopped buffer only): a line per packet, the file
 * once per va; its SH pairs kept. The window pass only reads it for its SH pairs. */
static void sd_load(struct sd *s, const uint32_t *w, uint32_t op, uint32_t at, uint64_t in)
{
	uint64_t va = (uint64_t)(w[1] & ~3u) | (uint64_t)w[2] << 32;
	uint32_t pairs = w[4] & 0x3fffu;
	if (!pairs || (s->window && op != 0x63u))
		return;
	uint32_t *v = malloc((size_t)pairs * 8u);
	size_t got = v ? grab(s, v, va, (size_t)pairs * 8u) / 8u : 0;
	char name[96], in_s[32];
	sd_where(in_s, sizeof in_s, in);
	const char *kind = op == 0x63u ? "sh" : op == 0x64u ? "uc" : "ctx";
	int was = sd_find(s, va);
	if (s->window)
		;
	else if (got && was >= 0 && !s->done[was].why[0])
		dprintf(s->txt, "load %s %u %#" PRIx64 " %zu%s\n", kind, at, va, got, in_s);
	else if (got && was >= 0)
		dprintf(s->txt, "load %s %u %#" PRIx64 " %zu skipped%s: %s\n", kind, at, va, got, in_s, s->done[was].why);
	else if (got && (s->nload == SD_LOADS || !sd_room(s)))
		s->load_over++;
	else if (got) {
		s->nload++;
		snprintf(name, sizeof name, "dcb-%s-%" PRIx64 ".bin", s->tag, va);
		int r = put(s, name, v, got * 8u);
		sd_mark(s, va, r ? s->put_why : NULL);
		if (!r)
			dprintf(s->txt, "load %s %u %#" PRIx64 " %zu%s\n", kind, at, va, got, in_s);
		else
			dprintf(s->txt, "load %s %u %#" PRIx64 " %zu skipped%s: %s\n", kind, at, va, got, in_s, s->put_why);
	} else
		dprintf(s->txt, "load %s %u %#" PRIx64 " 0 not readable%s\n", kind, at, va, in_s);
	for (size_t k = 0; op == 0x63u && k < got; k++)
		sd_sh(s, v[2 * k], v[2 * k + 1], at, in);
	free(v);
}

/* an indirect draw's or dispatch's arguments in the window (the layout: the comment at the stop
 * dump's start): written once per va, a line per packet */
static void sd_args(struct sd *s, const uint32_t *w, uint32_t op, uint32_t len, uint32_t at, uint64_t in)
{
	uint64_t bytes = op == 0x16u ? 12u : op == 0x24u ? 16u : op == 0x25u ? 20u : 0u;
	if (op == 0x2cu || op == 0x38u) {       /* the _MULTI forms: count (dword 5) records, stride (dword 8) */
		uint64_t rec = op == 0x38u ? 20u : 16u;
		if (len < 9u)
			return;
		bytes = rec + (w[5] ? (uint64_t)w[8] * (w[5] - 1u) : 0u);
		if (bytes > SD_PROG_MAX)
			bytes = SD_PROG_MAX;
	}
	if (!bytes || len < 2u)
		return;
	char name[96], in_s[32], tail[192];
	sd_where(in_s, sizeof in_s, in);
	/* the compute engine's DISPATCH_INDIRECT (4 dwords, agc_submit.c): its arguments' address in
	 * the packet; the gfx ring's (3 dwords) reads the compute-type base (board run
	 * 20261218-165803-compute-setbase: the CP keeps one per SHADER_TYPE), the draws the
	 * graphics-type one (implied by that run, not measured) */
	uint64_t va;
	if (op == 0x16u && len == 4u)
		va = (uint64_t)w[1] | (uint64_t)w[2] << 32;
	else if (!s->ibase[op == 0x16u]) {
		dprintf(s->txt, "args %u - %" PRIu64 " no %s SET_BASE before it%s window\n", at, bytes,
			op == 0x16u ? "compute-type" : "graphics-type", in_s);
		return;
	} else
		va = s->ibase[op == 0x16u] + w[1];
	int was = sd_find(s, va);
	if (was >= 0) {
		sd_again(s, was, in_s, tail, sizeof tail);
		dprintf(s->txt, "args %u %#" PRIx64 " %" PRIu64 "%s\n", at, va, bytes, tail);
		return;
	}
	if (s->nargs == SD_ARGS || !sd_room(s)) {
		s->args_over++;
		return;
	}
	s->nargs++;
	static uint8_t a[SD_PROG_MAX];
	size_t got = grab(s, a, va, (size_t)bytes);
	if (!got) {
		sd_mark(s, va, "not readable");
		dprintf(s->txt, "args %u %#" PRIx64 " 0 not readable%s window\n", at, va, in_s);
		return;
	}
	snprintf(name, sizeof name, "dcb-%s-%" PRIx64 ".bin", s->tag, va);
	int r = put(s, name, a, got);
	sd_mark(s, va, r ? s->put_why : NULL);
	if (!r)
		dprintf(s->txt, "args %u %#" PRIx64 " %zu%s window\n", at, va, got, in_s);
	else
		dprintf(s->txt, "args %u %#" PRIx64 " %zu skipped%s window: %s\n", at, va, got, in_s, s->put_why);
}

/* the packets of p (the buffer, or a call's target at `in`) in the CP's order, as the dump above
 * reads them; a chain goes on in its target at the same depth, a call walks its target one deeper.
 * The window pass (s->window) writes only the window's programs and arguments and ends past it. */
static void sd_scan(struct sd *s, const uint32_t *p, uint32_t dw, unsigned depth, uint64_t in)
{
	uint32_t *mine = NULL;          /* the chained-to target being read (ours to free) */
	for (uint32_t i = 0; i < dw && !s->past;) {
		const uint32_t *w = p + i;
		uint32_t h = w[0];
		if (h == 0xffff1000u || h >> 30 != 3u) {
			i++;
			continue;
		}
		uint32_t len = ((h >> 16) & 0x3fffu) + 2u, op = (h >> 8) & 0xffu;
		if (len > dw - i)
			break;
		/* the packet's place in the buffer handed over: its dword there, or the jump's */
		uint32_t pos = in ? s->top : i;
		if (s->window && pos > s->win_hi) {
			s->past = true;
			break;
		}
		s->inw = s->window && pos >= s->win_lo;
		bool mine_too = !s->window || s->inw;   /* programs and arguments: this pass's */
		switch (op) {
		case 0x3fu:                     /* INDIRECT_BUFFER (COND_INDIRECT_BUFFER is longer: not followed) */
			if (len != 4u)
				break;
			if (!in)
				s->top = i;
			if ((w[3] >> 20) & 1u) {        /* a chain: the target in place of the rest */
				uint32_t ndw;
				uint64_t t = (uint64_t)(w[1] & ~3u) | (uint64_t)w[2] << 32;
				uint32_t *next = sd_target(s, w, i, in, &ndw);
				free(mine);
				mine = next;
				if (!next)
					return;
				p = next, dw = ndw, i = 0, in = t;
				continue;
			}
			if (depth == SD_DEPTH) {
				if (!s->window)
					dprintf(s->idx, "buffer %s: the call at dword %u not followed (more than %u nested "
						"calls)\n", s->tag, i, SD_DEPTH);
				break;
			} else {
				uint32_t ndw;
				uint32_t *b = sd_target(s, w, i, in, &ndw);
				if (b)
					sd_scan(s, b, ndw, depth + 1, (uint64_t)(w[1] & ~3u) | (uint64_t)w[2] << 32);
				free(b);
			}
			break;
		case 0x11u:                     /* SET_BASE (agc_submit.c OP_SET_BASE: dwords 2-3) */
			if (len == 4u)
#if AGC_SETBASE_MUTATION == 1          /* control (make check, m43): one base for both types */
				s->ibase[0] = s->ibase[1] = (uint64_t)(w[2] & ~7u) | (uint64_t)w[3] << 32;
#else
				s->ibase[w[0] >> 1 & 1u] = (uint64_t)(w[2] & ~7u) | (uint64_t)w[3] << 32;
#endif
			break;
		case 0x63u: case 0x64u: case 0x9fu:     /* LOAD_SH / UCONFIG / CONTEXT_REG_INDEX */
			if (s->progs && len >= 5u)
				sd_load(s, w, op, i, in);
			break;
		case 0x76u:                     /* SET_SH_REG */
			for (uint32_t k = 0; k + 2u < len; k++)
				sd_sh(s, (w[1] & 0xffffu) + k, w[2 + k], i, in);
			break;
		case 0x27u: case 0x2du: case 0x24u: case 0x25u: case 0x2cu: case 0x35u: case 0x38u: case 0x3au:
			if (s->window && s->inw)
				memset(s->pend, 0, 6);          /* the graphics stages: written just below */
			for (unsigned k = 0; s->progs && mine_too && k + 1 < sizeof k_lo / sizeof k_lo[0]; k++)
				sd_code(s, k_lo[k], i, in);
			if (s->window && s->inw)
				sd_args(s, w, op, len, i, in);
			break;
		case 0x15u: case 0x16u:         /* DISPATCH_DIRECT, DISPATCH_INDIRECT */
			if (s->window && s->inw)
				s->pend[6] = 0;
			if (s->progs && mine_too)
				sd_code(s, 0x20c, i, in);
			if (s->window && s->inw)
				sd_args(s, w, op, len, i, in);
			break;
		}
		i += len;
	}
	free(mine);
}

/* a wait's compare (agc_submit.c wait_holds: WAIT_REG_MEM function 0-6) */
static int sd_holds(const struct agc_memwait *w, uint64_t v)
{
	v &= w->mask;
	switch (w->func) {
	case 0: return 1;
	case 1: return v < w->ref;
	case 2: return v <= w->ref;
	case 3: return v == w->ref;
	case 4: return v != w->ref;
	case 5: return v >= w->ref;
	case 6: return v > w->ref;
	}
	return 0;
}

static const char *const sd_kind[] = { "WRITE_DATA", "RELEASE_MEM", "COPY_DATA", "COND_WRITE", "ATOMIC_MEM" };

/* the stopped window's bounds (the rule: the comment at the stop dump's start) into s->win_lo /
 * win_hi, dwords of the buffer handed over (p, dw), both included; its line in stop.txt */
__attribute__((unused)) static void sd_window(struct sd *s, const struct agc_pending_buf *b, const uint32_t *p,
					   uint32_t dw, uint32_t *narrow)
{
	bool have_s = false, have_e = false, have_m = false;
	uint32_t from = 0, to = 0, mid = 0;
	for (unsigned k = 0; k < b->nwaits; k++) {
		const struct agc_memwait *w = &b->wait[k];
		uint64_t v;
		if (w->at >= dw || dw - w->at < 4u || p[w->at] >> 30 != 3u)
			continue;
		uint32_t op = (p[w->at] >> 8) & 0xffu;          /* WAIT_REG_MEM, WAIT_REG_MEM64 (agc_submit.c) */
		uint64_t a = (uint64_t)p[w->at + 2] | (uint64_t)p[w->at + 3] << 32;
		if ((op != 0x3cu && op != 0x93u) || (a & ~7ull) != (w->va & ~7ull))
			continue;
		if (!ariel_mem_peek(w->va, w->wide ? 8u : 4u, &v) || !sd_holds(w, v))
			continue;
		if (!have_s || w->at > from)
			from = w->at, have_s = true;
	}
	for (unsigned k = 0; k < b->writes; k++) {
		const struct agc_write *w = &b->write[k];
		uint64_t v;
		if (w->kind != AGC_W_RELEASE_MEM || !w->value_known || w->at >= dw || (have_s && w->at <= from) ||
		    p[w->at] >> 30 != 3u || ((p[w->at] >> 8) & 0xffu) != 0x49u)
			continue;
		if (!ariel_mem_peek(w->va, w->bytes == 8u ? 8u : 4u, &v))
			continue;               /* not readable: whether it landed is not known */
		if (v == (w->bytes == 8u ? w->value : w->value & 0xffffffffu))
			continue;               /* landed */
		if (!have_e || w->at < to)
			to = w->at, have_e = true;
	}
	s->win_hi = have_e ? to : dw ? dw - 1u : 0u;
	s->win_lo = have_s ? from : s->win_hi + 1u > SD_WINDOW_DW ? s->win_hi + 1u - SD_WINDOW_DW : 0u;
	/* the narrowed start M: the last RELEASE_MEM inside the window, before E, whose label has landed
	 * (title F's #1115, 2026-12-18: every RELEASE_MEM up to dword 21034 landed, E was 21634, S 18066;
	 * the time bound passed on the programs of 18066-21034, which had finished) */
	for (unsigned k = 0; have_e && k < b->writes; k++) {
		const struct agc_write *w = &b->write[k];
		uint64_t v;
		if (w->kind != AGC_W_RELEASE_MEM || !w->value_known || w->at >= to || w->at <= s->win_lo ||
		    p[w->at] >> 30 != 3u || ((p[w->at] >> 8) & 0xffu) != 0x49u)
			continue;
		if (!ariel_mem_peek(w->va, w->bytes == 8u ? 8u : 4u, &v) ||
		    v != (w->bytes == 8u ? w->value : w->value & 0xffffffffu))
			continue;               /* not landed, or not known */
		if (!have_m || w->at > mid)
			mid = w->at, have_m = true;
	}
#if AGC_STOPDUMP_MUTATION == 9          /* control (make check, m42): no narrowed pass */
	have_m = false;
#endif
	*narrow = have_m ? mid : s->win_lo;
	char end[96];
	if (have_e)
		snprintf(end, sizeof end, "the RELEASE_MEM at dword %u, the first%s whose label has not landed", to,
			 have_s ? " after it" : "");
	else
		snprintf(end, sizeof end, "the buffer's end (no RELEASE_MEM%s whose label has not landed)",
			 have_s ? " after it" : "");
	if (have_s)
		dprintf(s->idx, "buffer %s: window dwords %u-%u: from the wait at dword %u, the last that holds now, to "
			"%s\n", s->tag, s->win_lo, s->win_hi, from, end);
	else
		dprintf(s->idx, "buffer %s: window dwords %u-%u: a fallback, no wait of this buffer holds now: the %u "
			"dwords up to %s\n", s->tag, s->win_lo, s->win_hi, SD_WINDOW_DW, end);
	if (have_m)
		dprintf(s->idx, "buffer %s: window dwords %u-%u first: from the RELEASE_MEM at dword %u, the last before "
			"%u whose label has landed\n", s->tag, mid, s->win_hi, mid, s->win_hi);
}

/* one pending buffer: its index lines, its dwords, its lines file, its jumps (and programs) */
static void sd_buffer(struct sd *s, const struct agc_pending_buf *b, bool stopped)
{
	if (b->queue)
		snprintf(s->tag, sizeof s->tag, "q%x-%u", b->queue, b->serial);
	else
		snprintf(s->tag, sizeof s->tag, "%u", b->serial);
	char qn[24];
	if (b->queue)
		snprintf(qn, sizeof qn, "queue %#x", b->queue);
	else
		snprintf(qn, sizeof qn, "graphics queue");
	dprintf(s->idx, "buffer %s: %s #%u, %u dwords at %#" PRIx64 ", %s%s\n", s->tag, qn, b->serial, b->dw, b->va,
		b->state, stopped ? ", THE STOPPED ONE" : "");
	for (unsigned k = 0; k < b->nwaits; k++) {
		const struct agc_memwait *w = &b->wait[k];
		uint64_t v;
		char now[48];
		bool known = ariel_mem_peek(w->va, w->wide ? 8u : 4u, &v);
		if (known)
			snprintf(now, sizeof now, "%#" PRIx64 ", %s", v, sd_holds(w, v) ? "holds" : "does not hold");
		else
			snprintf(now, sizeof now, "not readable");
		dprintf(s->idx, "buffer %s: %swait at dword %u on %#" PRIx64 " (now %s): function %u, reference %#" PRIx64
			", mask %#" PRIx64 "%s\n", s->tag, b->opening[k] ? "opening " : "", w->at, w->va, now, w->func,
			w->ref, w->mask, b->opening[k] ? " (carried on the CPU)" : "");
	}
	unsigned kept = 0;
	for (unsigned k = 0; k < b->nwaits; k++)
		kept += !b->opening[k];
	if (b->gpu_waits > kept)
		dprintf(s->idx, "buffer %s: %u more wait(s) not kept\n", s->tag, b->gpu_waits - kept);
	for (unsigned k = 0; k < b->writes; k++) {
		const struct agc_write *w = &b->write[k];
		uint64_t v;
		char now[48], val[48];
		if (ariel_mem_peek(w->va, w->bytes == 8u ? 8u : 4u, &v))
			snprintf(now, sizeof now, "%#" PRIx64, v);
		else
			snprintf(now, sizeof now, "not readable");
		if (w->value_known)
			snprintf(val, sizeof val, "%#" PRIx64, w->value);
		else
			snprintf(val, sizeof val, "a value read from memory");
		dprintf(s->idx, "buffer %s: writes %#" PRIx64 " (now %s, %u bytes): last by %s at dword %u, %s%s; %u "
			"write(s) there\n", s->tag, w->va, now, w->bytes, w->kind < 5 ? sd_kind[w->kind] : "?", w->at, val,
			w->kind == AGC_W_ATOMIC_MEM ? " (atomic source)" : "", w->count);
	}
	if (b->writes_lost)
		dprintf(s->idx, "buffer %s: %u write(s) to other locations not kept\n", s->tag, b->writes_lost);

	uint32_t *p = b->dw ? malloc((size_t)b->dw * 4u) : NULL;
	size_t got = p ? grab(s, p, b->va, (size_t)b->dw * 4u) : 0;
	got &= ~(size_t)3u;
	char name[64];
	snprintf(name, sizeof name, "dcb-%s.bin", s->tag);
	if (got < (size_t)b->dw * 4u)
		dprintf(s->idx, "buffer %s: %zu of its %u bytes readable\n", s->tag, got, b->dw * 4u);
	if (!got || put(s, name, p, got)) {
		free(p);
		return;
	}
	snprintf(name, sizeof name, "dcb-%s.txt", s->tag);
	s->txt = openat(s->dir, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
	bool txt = s->txt >= 0;
	if (!txt) {
		skip(s, name, strerror(errno));
		s->txt = open("/dev/null", O_WRONLY | O_CLOEXEC);      /* its lines go nowhere */
	} else
		own(s->txt);
	s->progs = stopped;
	s->ndone = s->nib = s->nprog = s->nload = s->nargs = s->ib_over = s->prog_over = s->load_over = 0;
	s->args_over = 0;
	s->followed = 0;
	s->budget_said = false;
	memset(s->sh_set, 0, sizeof s->sh_set);
#if AGC_STOPDUMP_MUTATION != 7          /* control (make check, m38): no window first, the old order */
	if (stopped) {
		/* the window first: its programs and arguments before the walk writes anything else; the
		 * narrowed part (from M) before the rest of it (from S) */
		uint32_t narrow, wide;
		sd_window(s, b, p, (uint32_t)(got / 4u), &narrow);
		wide = s->win_lo;
		for (int pass = narrow > wide ? 0 : 1; pass < 2; pass++) {
			s->win_lo = pass ? wide : narrow;
			s->window = true, s->past = false, s->top = 0;
			memset(s->ibase, 0, sizeof s->ibase);
			s->followed = 0;        /* each pass its own jump budget (the second still reaches E) */
			memset(s->pend, 0, sizeof s->pend);
			memset(s->sh_set, 0, sizeof s->sh_set);    /* no program of the first pass said at a draw */
			sd_scan(s, p, (uint32_t)(got / 4u), 0, 0);
			s->inw = true;
			sd_flush(s, 0, sizeof s->pend);
		}
		s->window = s->inw = s->past = false;
		if (syncfs(s->dir))                     /* the window's files, written without their own fsync */
			skip(s, "the window's files (their syncfs)", strerror(errno));
		else if (g_sd_hook)
			g_sd_hook(AGC_SD_HOOK_SYNC, 1, 1);
		s->followed = 0;
		s->budget_said = false;
		memset(s->ibase, 0, sizeof s->ibase);
		memset(s->sh_set, 0, sizeof s->sh_set);
	}
#endif
	sd_scan(s, p, (uint32_t)(got / 4u), 0, 0);
	free(p);
	off_t tb = txt ? lseek(s->txt, 0, SEEK_END) : 0;
	int err = txt && fsync(s->txt) ? errno : 0;
	if (s->txt >= 0 && close(s->txt) && txt && !err)
		err = errno;
	if (err)
		skip(s, name, strerror(err));
	else if (txt) {
		s->files++;
		printf("[stopdump] %s/%s (%lld bytes)\n", g_sd_last, name, (long long)tb);
	}
	char why[96];
	if (s->ib_over) {
		snprintf(why, sizeof why, "%u more jump target(s), past the bound of %u", s->ib_over, SD_IBS);
		skip(s, s->tag, why);
	}
	if (s->prog_over) {
		snprintf(why, sizeof why, "%u more program(s), past the bound of %u", s->prog_over, SD_PROGS);
		skip(s, s->tag, why);
	}
	if (s->args_over) {
		snprintf(why, sizeof why, "%u more indirect argument range(s), past the bound of %u", s->args_over, SD_ARGS);
		skip(s, s->tag, why);
	}
	if (s->load_over) {
		snprintf(why, sizeof why, "%u more register array(s), past the bound of %u", s->load_over, SD_LOADS);
		skip(s, s->tag, why);
	}
	fsync(s->dir);
}

/* the path's folders from / (absolute, no "..") with O_NOFOLLOW, the missing ones made 0700; then a
 * new folder <pid>-<time> in it: its descriptor, or -1 with errno */
#if AGC_STOPDUMP_MUTATION == 3          /* control (make check, m31): links followed */
#define SD_NOFOLLOW 0
#else
#define SD_NOFOLLOW O_NOFOLLOW
#endif
static int sd_open_dir(const char *path, char *made, size_t n)
{
	if (!path || path[0] != '/') {
		errno = EINVAL;
		return -1;
	}
	int fd = open("/", O_DIRECTORY | O_CLOEXEC);
	char comp[256];
	for (const char *c = path; fd >= 0 && *c;) {
		while (*c == '/')
			c++;
		size_t l = strcspn(c, "/");
		if (!l)
			break;
		if (l >= sizeof comp || (l == 2 && c[0] == '.' && c[1] == '.')) {
			close(fd);
			errno = EINVAL;
			return -1;
		}
		memcpy(comp, c, l);
		comp[l] = 0;
		c += l;
		bool fresh = !mkdirat(fd, comp, 0700);
		int next = openat(fd, comp, O_DIRECTORY | SD_NOFOLLOW | O_CLOEXEC);
		int e = errno;
		if (next >= 0 && fresh) {
			own(next);
			fsync(fd);
		}
		close(fd);
		fd = next;
		errno = e;
	}
	if (fd < 0)
		return -1;
	time_t t = time(NULL);
	struct tm tm;
	gmtime_r(&t, &tm);
	char name[64];
	int dir = -1, e = EEXIST;
	for (unsigned k = 0; k < 10 && dir < 0 && e == EEXIST; k++) {
		int l = snprintf(name, sizeof name, "%d-%04d%02d%02dT%02d%02d%02dZ", (int)getpid(), tm.tm_year + 1900,
				 tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
		if (k)
			snprintf(name + l, sizeof name - (size_t)l, "-%u", k);
		if (mkdirat(fd, name, 0700)) {
			e = errno;
			continue;
		}
		dir = openat(fd, name, O_DIRECTORY | SD_NOFOLLOW | O_CLOEXEC);
		e = errno;
	}
	if (dir >= 0) {
		own(dir);
		fsync(fd);
		snprintf(made, n, "%s/%s", strcmp(path, "/") ? path : "", name);
	}
	close(fd);
	errno = e;
	return dir;
}

static int stop_dump(uint32_t queue, uint32_t serial, const char *why);

int ariel_agc_stop_dump(uint32_t queue, uint32_t serial, const char *why)
{
	ariel_agc_submit_open_gates();          /* no GPU left at a gate while the files are written */
	uint32_t was = 0;
	if (!__atomic_compare_exchange_n(&g_sd_state, &was, 1u, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
		/* another stop's dump: waited for (at most its own bound and 1 s), so this stop's teardown
		 * does not start under it */
#if AGC_STOPDUMP_MUTATION != 6          /* control (make check, m34): the second stop does not wait */
		uint64_t t0 = mono_ns();
		while (__atomic_load_n(&g_sd_state, __ATOMIC_SEQ_CST) == 1u && mono_ns() - t0 < g_sd_ns + 1000000000ull) {
			if (g_sd_hook)
				g_sd_hook(AGC_SD_HOOK_WAIT, 0, 0);
			struct timespec ts = { 0, 1000000 };
			nanosleep(&ts, NULL);
		}
#endif
		printf("[stopdump] another stop's dump %s (once per process)\n",
		       __atomic_load_n(&g_sd_state, __ATOMIC_SEQ_CST) == 2u ? "finished" : "still running after the wait");
		return 0;
	}
	if (g_sd_hook)
		g_sd_hook(AGC_SD_HOOK_HOLD, 0, 0);
	int r = stop_dump(queue, serial, why);
	__atomic_store_n(&g_sd_state, 2u, __ATOMIC_SEQ_CST);
	return r;
}

static int stop_dump(uint32_t queue, uint32_t serial, const char *why)
{
	struct sd *s = calloc(1, sizeof *s);
	if (!s)
		return -1;
	s->t0 = mono_ns();
	char base[512] = "";
	if (g_sd_base)
		snprintf(base, sizeof base, "%s", g_sd_base);
	else if (ariel_root && ariel_root())
		snprintf(base, sizeof base, "%s/system_data/priv/ariel/stop-dumps", ariel_root());
	const char *fallback = g_sd_fallback ? g_sd_fallback : "/tmp/ariel-stop-dumps";
	s->dir = base[0] ? sd_open_dir(base, g_sd_last, sizeof g_sd_last) : -1;
	if (s->dir < 0) {
		printf("[stopdump] %s: %s (a symbolic link on the path is never followed); %s instead\n",
		       base[0] ? base : "no system root", base[0] ? strerror(errno) : "not linked", fallback);
		s->dir = sd_open_dir(fallback, g_sd_last, sizeof g_sd_last);
	}
	if (s->dir < 0) {
		printf("[stopdump] %s: %s; nothing written\n", fallback, strerror(errno));
		g_sd_last[0] = 0;
		free(s);
		return -1;
	}
	s->idx = openat(s->dir, "stop.txt", O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
	s->mfd = memfd_create("ariel-stop-dump", MFD_CLOEXEC);
	if (s->idx < 0 || s->mfd < 0) {
		printf("[stopdump] %s: %s; nothing written\n", g_sd_last, strerror(errno));
		if (s->idx >= 0)
			close(s->idx);
		if (s->mfd >= 0)
			close(s->mfd);
		close(s->dir);
		free(s);
		return -1;
	}
	own(s->idx);
	time_t t = time(NULL);
	struct tm tm;
	gmtime_r(&t, &tm);
	const char *title = ariel_title_id ? ariel_title_id() : NULL;
	if (queue)
		dprintf(s->idx, "Ariel stop dump (agc_dump.c ariel_agc_stop_dump): %s; queue %#x buffer #%u\n", why,
			queue, serial);
	else
		dprintf(s->idx, "Ariel stop dump (agc_dump.c ariel_agc_stop_dump): %s; graphics queue buffer #%u\n",
			why, serial);
	char stamp[ARIEL_STAMP_LINE];   /* the second line: the commits (build_stamp.h), as ariel-run's log's first */
	ariel_stamp_line(stamp, sizeof stamp, g_sd_stamp_image, ARIEL_STAMP_HOT, ARIEL_STAMP_SYSRUN, NULL);
	dprintf(s->idx, "%s\n", stamp);
	dprintf(s->idx, "pid %d, title %s, %04d-%02d-%02dT%02d:%02d:%02dZ; bounds: %llu bytes, %.1f s, %u buffers; per "
		"buffer %u jump targets, %u nested calls, %u dwords followed, %u programs of at most %u bytes, %u "
		"register arrays and %u indirect argument ranges (the stopped buffer's)\n", (int)getpid(),
		title && *title ? title : "-", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min,
		tm.tm_sec, (unsigned long long)SD_BYTES, g_sd_ns / 1e9, SD_BUFS, SD_IBS, SD_DEPTH, SD_BUDGET, SD_PROGS,
		SD_PROG_MAX, SD_LOADS, SD_ARGS);
	fsync(s->idx);
	static struct agc_pending_buf list[SD_BUFS];
	unsigned all = ariel_agc_submit_pending_list(list, SD_BUFS), n = all < SD_BUFS ? all : SD_BUFS;
	int first = -1;
	for (unsigned k = 0; k < n; k++)
		if (list[k].queue == queue && list[k].serial == serial)
			first = (int)k;
	if (first < 0)
		dprintf(s->idx, "the stopped buffer is not among the pending ones\n");
	else
		sd_buffer(s, &list[first], true);
	for (unsigned k = 0; k < n; k++)
		if ((int)k != first)
			sd_buffer(s, &list[k], false);
	close(s->mfd);
	if (all > n) {
		char w[64];
		snprintf(w, sizeof w, "past the bound of %u buffers", SD_BUFS);
		char what[48];
		snprintf(what, sizeof what, "%u more pending buffer(s)", all - n);
		skip(s, what, w);
	}
	double ms = sd_ns(s) / 1e6;
	dprintf(s->idx, "end: %u file(s), %llu bytes, %u skip(s), %.1f ms\n", s->files, (unsigned long long)s->bytes,
		s->skipped, ms);
	off_t ib = lseek(s->idx, 0, SEEK_END);
	int err = fsync(s->idx) ? errno : 0;
	if (close(s->idx) && !err)
		err = errno;
	if (!err)
		printf("[stopdump] %s/stop.txt (%lld bytes)\n", g_sd_last, (long long)ib);
	fsync(s->dir);
	close(s->dir);
	printf("[stopdump] %u pending buffer(s) (the stopped one %s #%u%s): %u file(s), %llu bytes, %u skip(s), %.1f ms, "
	       "in %s%s%s\n", all, queue ? "compute" : "graphics", serial, first < 0 ? " not among them" : "", s->files,
	       (unsigned long long)s->bytes, s->skipped, ms, g_sd_last, err ? "; stop.txt: " : "", err ? strerror(err) : "");
	free(s);
	return 0;
}
