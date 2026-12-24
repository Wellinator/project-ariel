// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/agc_submit.c (research/libSceAgcDriver-spec.md): the
 * checks a title's command buffer passes before it goes to the GPU. A buffer shaped like title A's
 * first one is written with Ariel's own libSceAgc (libs/agc_cb.c) into a test arena that stands for
 * GPU-visible memory; it must pass, and each defect put into a copy must stop the run (exit 7).
 * Then the submission itself against a fake GPU (ariel_agc_gpu() below): the IBs of the one
 * submission (the preamble, the runs where they lie, a mark after each cut) and the order the
 * worker carries the cuts out in (each after its mark's label, the fence last); a fence that does
 * not signal stops; control: with a mark whose label never arrives, the flip after it is not
 * carried out and the run stops. ARIEL_DIAG_HTILE (a diagnosis): "off" clears DB_Z_INFO's
 * TILE_SURFACE_ENABLE in the array and nothing else; control: no key leaves the value; the retired
 * "pipe-aligned" stops. The internal register defaults after the preamble
 * (sdk/PROPOSAL-htile-surface.md 3A): versions 8, 10, 11, 13 write their table's context registers
 * last, DB_HTILE_SURFACE 0x00040000 for 8 and 10; controls: RADV's 0x00040002 expected is one
 * mismatch, a cut past the end fails all; no sceAgcInit and versions 7 and 9 write none. The initial
 * context (research/clean-room/agc-defaults.md section 7): the data file's 92 registers written once
 * with version 11's value; control (m46, INITIAL_CTX_MUTATION 1): the last one left out.
 * sceAgcDcbJump (sdk/PROPOSAL-dcb-jump.md): a chain, a call and a chain inside a call give the
 * target's runs in the CP's order, the packet left out, a flip in the target cut there; control:
 * the chain unchained reads the word after it and stops; a zero size, an unmapped target, a
 * predicated jump, a loop, deep calls, a jump in a COND_EXEC range and in a compute buffer stop.
 * The flat slot (sdk/PROPOSAL-flat-slot.md): gfx10 instruction lengths from llvm-mc; a draw's
 * v_interp_mov P10 / P20 of a flat input rewritten to P0 once, smooth reads, literals and words
 * past the end untouched; a flat / smooth change and an unknown encoding stop; control:
 * ARIEL_FLAT_SLOT=0 changes nothing. The 3A stop's record: the packet that set PGM_LO_PS
 * (SET_SH_REG, LOAD_SH_REG_INDEX), each read input's SPI_PS_INPUT_CNTL now and at the first draw
 * decoded (smooth, default), the reads with their original slots, s_getpc_b64 / _setpc / _swappc,
 * the file holding the original bytes; control (m21): the original slot not kept. A passthrough
 * input (0x420, sdk/PROPOSAL-flat-slot-amendment1.md 5A) is not flat: a first draw with it rewrites
 * nothing and its later smooth draw passes, a read rewritten at a true flat draw that meets it stops,
 * title H's 0x402..0x407 rewritten as before; control (m24): FLAT_SHADE alone counted as flat. A
 * rewritten read that meets a default input passes when its channel's constant is 0 (.x / .y under
 * 0x120, .w under 0x220), stops otherwise (.w under 0x120, 0x320, .x with .w in either order) and
 * with FP16_INTERP_MODE (named); an fp16 input with FLAT_SHADE (0x80422) is flat, rewritten as
 * before; control (m25): every default input stops. M1 (the system closes the title): the gates open during and
 * after a close, the control holds them as before. GPU time per frame (sdk/PROPOSAL-gpu-frame-time.md):
 * the split of the busy time at the flips fed numbers (an empty gate out, an overlapping one once, the
 * gap between buffers out, the pass apart, a missing stamp unknown), controls the wall span and the
 * pass not subtracted; the worker with scripted stamps (the stamps' IBs first and last, two frames,
 * each flip carrying its frame). A flip from the CPU (3A) takes the buffers finished before it, the
 * running one goes to the next frame; control: a buffer's end not kept for it. The waits carried on
 * the CPU (sdk/PROPOSAL-compute-queue/amendment-2.md, W-A, W2-a, W3, W4-a): title D's and title C's
 * shapes give one job per part between their opening waits, in order, the wait packets left out;
 * nothing past a wait that does not hold; a wait after state or on a register
 * stays in its job, one with operation bits not 0 stops by name (control m45: it does not); the eight functions, both widths, the mask; function 7 stops anywhere (control:
 * function 6 after state runs); the names of the queued work (B1 below); the 2 s line, the lines every interval after it
 * (control: a longer interval gives one) and the report; a cut frame's GPU time is its jobs' (control:
 * the same stamps read as one job give the hold's span). Controls: the cut off gives the single job of before; a label written with another value
 * does not release. The names of the queued work (sdk/PROPOSAL-vm-unmap-sync/proposal.md Amendment 1,
 * B1: ariel_agc_submit_names, what an unmap must not remove): a held wait's label is named, the
 * factor ring while a graphics buffer is queued; controls: the ranges right above and below the
 * label are not, the ring with only a compute queue busy is not, and after the release and the
 * drain neither is. A wait already passed in the running buffer is no longer named while the one
 * after it still is, and a buffer queued behind the held head is named (controls: test_agc_submit_m5
 * reads the running buffer from its first cut, AGC_NAMES_MUTATION 1; test_agc_submit_m6 reads only
 * the head buffer, AGC_NAMES_MUTATION 2). The GL2 write-back (sdk/PROPOSAL-compute-queue/amendment-3.md,
 * wb_tests): a held wait whose label becomes visible only at a write-back job ends, on a compute and
 * on the graphics queue; the period and at most one outstanding; none for a wait that holds at once;
 * a refused one reported and the wait polled on (control: test_agc_submit_m7, AGC_WB_MUTATION 1).
 * From the system's own VM (amendment-4.md, wb_vm_tests): with the title's VM blocked the wait
 * still passes, every write-back to AGC_WB_SYSTEM_VM and none to the held queue's context; a VM
 * not made is named once and amendment 3's path taken (control: test_agc_submit_m8,
 * AGC_WB_MUTATION 2, amendment 3's path).
 * Fix A (research/teardown-freeze.md, section 6; stop_settle_tests): a stop settles the queues
 * before its exit (ariel_agc_submit_settle_stop, called here by the stand-in ariel_stop as the
 * loader's does): run 15's shape, a compute buffer held at its opening wait whose value another
 * queue leaves in the GL2, is handed over and carried out before the exit when a title thread
 * stops; when the graphics worker itself stops (its fence wait failed), the other queue's hold is
 * still carried out, the worker's own queue is not waited for (counted apart, well under the
 * bound) and its own last submission's fence is waited for once more; a graphics buffer at a
 * rendering wait whose display buffer never leaves the screen, queued when the stop comes, is
 * carried out with its gate opened (the process marked ending), not stopped after 2 s. Controls
 * (AGC_STOP_MUTATION): m9 (1) does not settle, and the "stop settle:" checks of the first two
 * cases fail; m10 (2) waits for the worker's own queue too; m11 (3) does not wait for the worker's
 * own last submission; m12 (4) does not mark the process ending, and the gate case fails.
 * Fix B (stop_kernel_child): a graphics job that never signals (title D's tess3: hung on the GPU, the
 * graphics worker stops) keeps the process until the fake kernel times it out 300 ms after the stop
 * (its fence then answers -62 ETIME): the exit comes after it and the [settle] line names it; a fence
 * that never signals ends the wait at the bound (400 ms here), the exit regardless; a stop with
 * nothing on a ring writes no such line (the fast path); a compute submission still in flight when
 * the settle ends is waited for, then its fence (stop_race_child); the run's end / import trap settle
 * waits the same way for a compute fence (settle_end_child). Controls: m13 (AGC_STOP_MUTATION 5)
 * exits without waiting for the kernel, and the "stop settle: kernel" checks fail (m9 too: no
 * settle); m14 (6) does not wait for a submission in flight, and the race case fails; m15 (7) enters
 * the wait with nothing open, and the fast-path check fails. Two hung jobs on one ring, the second
 * timed out after the first's reset (stop_rearm_child): the bound is re-armed once and both are
 * answered; control m16 (8) never re-arms. A refused submission leaves nothing in flight
 * (refused_settle_child): the run's end settle does not wait the bound.
 * The report of a graphics buffer that does not finish (tess_list_tests: its cut not reached, its
 * fence not signalled, its fence wait failed in run_job and during a hold on the CPU) names each
 * tessellated draw it holds with the walk line's fields, a draw without HS_EN not, one in a jump
 * target at its dword there; past 32 the rest counted (controls: test_agc_submit_m18,
 * AGC_TESS_MUTATION 1, drops the second draw unsaid; test_agc_submit_m20, AGC_TESS_MUTATION 2, the
 * failed fence waits without the list); after 20 tessellated buffers carried out a stopped one still
 * gets a list (control: test_agc_submit_m22, AGC_TESS_MUTATION 3, lists never given back), and
 * with the table full the draws are counted, none kept (control: test_agc_submit_m23,
 * AGC_TESS_MUTATION 4, the full table's line without the count). The same report lists the buffer's
 * jumps with their dwords and the cut each lies before, and a draw in a jump target names the jump
 * that leads to it (tess_jump_tests; control: test_agc_submit_m28, AGC_JUMPS_MUTATION 1, calls not
 * listed); the run's first tessellated draw prints its registers and the four V# at the HS user
 * SGPRs 10-11 once (tess_dump_tests; control: test_agc_submit_m26, AGC_TESS_DUMP_MUTATION 1, the
 * number of records from word 3), with the ranked registers and an indirect draw's count and
 * arguments (control: test_agc_submit_m27, AGC_TESS_DUMP_MUTATION 2, the arguments' offset left
 * out). The "[gpu-alloc]" line (alloc_log_tests,
 * libs/gpu_alloc_log.h) carries VA range, size, domain and purpose, a BO of the system's own VM
 * marked (control: test_agc_submit_m19, ARIEL_GPU_ALLOC_LOG_MUTATION 1, leaves the size out).
 * The stop dump (stop_dump_tests, libs/agc_dump.c ariel_agc_stop_dump): at a cut stop the stopped
 * buffer, its called jump target, the end of nine chains past it, its pixel shader and a register
 * array loaded three times (one file) written with their bytes to a new folder under the one the test
 * names, a line per file before the stop; the program's and the targets' page unmapped after the
 * hand-over said as not readable, no fault; a symbolic link on the path refused, the fallback used;
 * the time bound passed after a file's first 1 MiB chunk keeps it at 1 MiB, said as a skip
 * (sd_late_test, driven by the test hook, no wait); two stops at once: the second waits for the
 * first one's dump, one folder (sd_two_test, the first dump held by the hook).
 * The stopped window first: with a bound that lets four files through, the window's programs and
 * indirect arguments are written, and no code line calls a program not written "again"
 * (sd_window_test). Controls: test_agc_submit_m29 (AGC_STOPDUMP_MUTATION 1, no jump target
 * written), m30 (2, direct reads: SIGSEGV on the unmapped page), m31 (3, links followed), m33 (5,
 * the bound not looked at between chunks), m34 (6, the second stop does not wait), m38 (7, the
 * window not first), m39 (8, a program marked written before its file is).
 * Run by `make -C system check`. Exit 0 = every expectation held and the control failed as it must.
 */
#include <dirent.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "agc_defaults.h"
#include "agc_private.h"
#include "agc_regdefs_tsv.h"
#include "build_stamp.h"
#include "gpu_alloc_log.h"
#include "mem_peek.h"
#include "process.h"
#include "ariel/cmdbuf.h"
#include "ariel/compute.h"
#include "ariel/draw.h"

struct ariel_process g_ariel;

static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }

static char *g_log;
static pthread_mutex_t g_loglock = PTHREAD_MUTEX_INITIALIZER;
/* fix A (stop_settle_tests): when on, the stand-in stop settles as the loader's ariel_stop does and
 * records, in memory shared with the parent, what the settle gave and whether the held buffer's part
 * after its wait reached the fake GPU before the exit */
struct stop_settle {
	volatile int on, called, passed;
	volatile unsigned left;
	volatile double ms;
	volatile uint64_t settle_ns, exit_ns;   /* fix B: the stand-in's bound (0: 3 s); when it returned */
	char line[1024];
};
/* fix B (stop_kernel_child): the fake kernel's job timeout. When on, the graphics fence never signals
 * until tdr_ns (set by the stand-in stop to its call + delay_ns; delay_ns 0: never); then it answers
 * rc (-62 ETIME, the guilty job's, amdgpu_fence.c:805) and counts the answer. In shared memory */
struct hang_fake {
	volatile int on, rc, answered;
	volatile uint64_t delay_ns, tdr_ns, answered_ns;
	/* cq: 1 compute fences hang instead of the graphics ones, 2 both (the compute ones cq_extra_ns
	 * after the graphics timeout: a second hung job on the same ring); honest: a wait before the
	 * stop blocks its whole timeout (else it answers "not signaled" at once); submit_ms: a compute
	 * submission takes this long (the race of a submission in flight); refuse: every compute
	 * submission refused (-5); park_after: the stops after this many wait until the exit (a worker's
	 * own stop when its fence ends with -62 while the first stop's exit waits) */
	volatile int cq, honest, submit_ms, refuse, park, park_after, stops;
	volatile uint64_t cq_extra_ns;
};
static struct hang_fake *g_hang;
static struct stop_settle *g_ss;
static unsigned count_of(const char *s, const char *what);
static uint64_t mono_ns(void);
void ariel_stop(const char *why)
{
	if (g_hang && g_hang->on && g_hang->park && __atomic_fetch_add(&g_hang->stops, 1, __ATOMIC_SEQ_CST) >= g_hang->park_after)
		for (;;) {
			struct timespec t = { 1, 0 };
			nanosleep(&t, NULL);
		}
	printf("[stop] %s", why);
	fflush(stdout);
	if (g_log) {            /* the reason into the shared log, for the checks that read it */
		pthread_mutex_lock(&g_loglock);
		size_t n = strlen(g_log);
		snprintf(g_log + n, 4096 - n, "STOP %s", why);
		pthread_mutex_unlock(&g_loglock);
	}
	if (g_ss && g_ss->on) {
		uint64_t t0 = mono_ns();
		if (g_hang && g_hang->on)       /* fix B: the kernel's timeout falls delay_ns after the stop */
			g_hang->tdr_ns = g_hang->delay_ns ? t0 + g_hang->delay_ns : UINT64_MAX;
		g_ss->left = ariel_agc_submit_settle_stop(g_ss->settle_ns ? g_ss->settle_ns : 3000000000ull, g_ss->line,
							  sizeof g_ss->line);
		g_ss->exit_ns = mono_ns();
		g_ss->ms = (g_ss->exit_ns - t0) / 1e6;
		pthread_mutex_lock(&g_loglock);
		g_ss->passed = count_of(g_log, "S32: P") == 2;
		pthread_mutex_unlock(&g_loglock);
		g_ss->called = 1;
	}
	_exit(7);
}

/* the arena stands for GPU-visible memory; everything else is not. One 16 KiB page, as the title's
 * mappings (kernel_direct.c); g_visible_end, when set, ends the visible part inside it (a check that
 * the flat-slot scan does not read past a visible end in the middle of a page) */
static uint32_t g_arena[4096] __attribute__((aligned(16384)));
static uint32_t *g_visible_end;
/* tess_jump_tests: [g_gone_lo, g_gone_hi) counts as GPU-visible though nothing is mapped there for
 * the CPU (the title's memory unmapped after the GPU's record of it, the B1 gap) */
static uint64_t g_gone_lo, g_gone_hi;
int ariel_gpu_range(uint64_t va, uint64_t len)
{
	if (va >= g_gone_lo && va < g_gone_hi && len <= g_gone_hi - va)
		return 1;
	uint64_t lo = (uint64_t)(uintptr_t)g_arena;
	uint64_t hi = g_visible_end ? (uint64_t)(uintptr_t)g_visible_end : lo + sizeof g_arena;
	return va >= lo && va <= hi && len <= hi - va ? 1 : 0;   /* va past hi: not hi - va wrapped */
}
int ariel_videoout_is_open(int handle) { return handle == 1; }
/* kernel_direct.c is not linked here: no flexible mapping, nothing quarantined */
void ariel_direct_quarantine_drain(void) {}
/* the factor ring the title set (agc_driver.c): none until a test sets one */
static uint64_t g_tf_ring;
void ariel_agc_tf_ring(uint64_t *base, uint32_t *size) { *base = g_tf_ring, *size = g_tf_ring ? 0x3fff8u : 0; }
bool ariel_agc_workload_stream_registered(uint32_t id) { return id == 1; }   /* the test's one stream */

/* the fake GPU: what it was given and what the worker did, in order, in memory a forked child
 * shares with the parent */
static uint32_t g_labels[AGC_MAX_MARKS];
static int g_wait_rc;
static int g_lost_mark = -1;            /* this mark's label never arrives */
static unsigned g_lost_after;           /* ... in the graphics submissions after this many (parts_tests) */
static bool g_exit_in_submit;           /* M1: ariel_agc_submit_exiting() inside the submission */
static void logf_(const char *fmt, unsigned long long a, unsigned long long b, unsigned long long c)
{
	pthread_mutex_lock(&g_loglock);     /* several workers log at once (one per queue) */
	size_t n = strlen(g_log);
	snprintf(g_log + n, 4096 - n, fmt, a, b, c);
	pthread_mutex_unlock(&g_loglock);
}
static int f_preamble(struct agc_ib *ib) { *ib = (struct agc_ib){ 0xfeed00000ull, 120 }; return 0; }
/* when set (the W-A tests), a graphics submission writes the values its title IBs' RELEASE_MEMs
 * release (data_sel 1 a 32-bit value, 2 a 64-bit one; mesa sid.h EOP_DATA_SEL_*), as the GPU would */
static bool g_fake_writes;
static unsigned g_stamp_jobs;          /* the fake GPU's graphics submissions in this process */
static void fake_releases(const struct agc_ib *ib)
{
	const uint32_t *b = (const uint32_t *)(uintptr_t)ib->va;
	for (uint32_t i = 0; i < ib->dw;) {
		uint32_t n = b[i] == 0xffff1000u ? 1u : ((b[i] >> 16) & 0x3fffu) + 2u, sel = (b[i + 2] >> 29) & 7u;
		if (b[i] != 0xffff1000u && ((b[i] >> 8) & 0xffu) == 0x49u && n == 8u && (sel == 1u || sel == 2u)) {
			uint64_t at = (uint64_t)b[i + 3] | (uint64_t)b[i + 4] << 32;
			if (sel == 1u)
				*(volatile uint32_t *)(uintptr_t)at = b[i + 5];
			else
				*(volatile uint64_t *)(uintptr_t)at = (uint64_t)b[i + 5] | (uint64_t)b[i + 6] << 32;
		}
		i += n;
	}
}
static int f_mark(unsigned k, uint32_t v, struct agc_ib *ib)
{
	*ib = (struct agc_ib){ 0xabc000000ull + k * 256u, (uint32_t)v };
	return 0;
}
static uint32_t f_label(unsigned k) { return k < AGC_MAX_MARKS ? g_labels[k] : 0; }
/* tess_jump_tests: a value the "GPU" writes when the job is handed to it (after the walk, before
 * the stop), so a stop's read can be told from the walk's */
static uint32_t *g_submit_poke, g_submit_poke_value;
static int f_submit(const struct agc_ib *ibs, unsigned n, uint64_t *seq)
{
	uint64_t base = (uint64_t)(uintptr_t)g_arena;
	if (g_submit_poke)
		*(volatile uint32_t *)g_submit_poke = g_submit_poke_value;
	for (unsigned i = 0; i < n; i++) {
		if (ibs[i].va == 0xfeed00000ull)
			logf_("P ", 0, 0, 0);
		else if (ibs[i].va == 0xeee000000ull || ibs[i].va == 0xeee000001ull)
			logf_("S%llu ", ibs[i].va - 0xeee000000ull, 0, 0);
		else if (ibs[i].va >= 0xbbb000000ull && ibs[i].va < 0xbbb000000ull + AGC_MAX_MARKS * 256u)
			logf_("G%llu ", (ibs[i].va - 0xbbb000000ull) / 256u, 0, 0);
		else if (ibs[i].va >= 0xabc000000ull && ibs[i].va < 0xabc000000ull + AGC_MAX_MARKS * 256u) {
			unsigned k = (unsigned)((ibs[i].va - 0xabc000000ull) / 256u);
			logf_("M%llu ", k, 0, 0);
			if ((int)k != g_lost_mark || g_stamp_jobs < g_lost_after)
				g_labels[k] = ibs[i].dw;    /* the "GPU" writes the mark's value */
		} else if (ibs[i].va >= 0xabc000000ull && ibs[i].va < 0xac0000000ull) {
			logf_("M!%llu ", (ibs[i].va - 0xabc000000ull) / 256u, 0, 0);  /* past the slots: never written */
		} else {
			logf_("R%llu+%llu ", (ibs[i].va - base) / 4u, ibs[i].dw, 0);
		}
	}
	logf_("| ", 0, 0, 0);
	g_stamp_jobs++;
	for (unsigned i = 0; g_fake_writes && i < n; i++)
		if (ibs[i].va >= base && ibs[i].va < base + sizeof g_arena)
			fake_releases(&ibs[i]);
	if (g_exit_in_submit)               /* M1: the system closes the title while the ioctl runs */
		ariel_agc_submit_exiting();
	*seq = 42;
	return 0;
}
/* fix B: a job hung on the GPU until the fake kernel's timeout */
static int hang_wait(uint64_t ns, uint64_t extra)
{
	uint64_t end = mono_ns() + ns;
	for (;;) {
		uint64_t now = mono_ns(), tdr = g_hang->tdr_ns;
		if (tdr && now >= tdr + extra) {
			__atomic_add_fetch(&g_hang->answered, 1, __ATOMIC_SEQ_CST);
			g_hang->answered_ns = now;
			return g_hang->rc;
		}
		if ((!tdr && !g_hang->honest) || now >= end)    /* before the stop: not signaled */
			return 1;
		struct timespec s = { 0, 200000 };
		nanosleep(&s, NULL);
	}
}
static int f_wait(uint64_t seq, uint64_t ns)
{
	if (g_hang && g_hang->on && g_hang->cq != 1)
		return hang_wait(ns, 0);
	logf_("W%llu ", seq, 0, 0);
	return g_wait_rc;
}
static int f_gate(unsigned k, uint32_t v, struct agc_ib *ib)
{
	*ib = (struct agc_ib){ 0xbbb000000ull + k * 256u, (uint32_t)v };
	return 0;
}
/* parts_gates (parts_tests): the gates' opening values logged ("O<slot>=<value>"), and the DCC pass's
 * time known for one slot only (g_dec_slot, its flush and pass ns), unknown for any other */
static bool g_log_gate_values;
static int g_dec_slot = -1;
static uint64_t g_dec_ns[2];
static void f_open_gate(unsigned k, uint32_t v)
{
	if (g_log_gate_values)
		logf_("O%llu=%llu ", k, v, 0);
	else
		logf_("O%llu ", k, 0, 0);
}
static int f_decompress(unsigned k, const struct agc_target *t, struct agc_ib *ib) { logf_("C%llu ", k, 0, 0); *ib = (struct agc_ib){ 0x30000u + k, 1 }; return 0; }
static int f_decompress_time(unsigned k, uint64_t ns[2])
{
	if (g_dec_slot < 0 || k != (unsigned)g_dec_slot)
		return -1;
	ns[0] = g_dec_ns[0], ns[1] = g_dec_ns[1];
	return 0;
}
/*
 * The fake compute queues: per queue its labels, which the "GPU" writes at the submission; a held
 * queue (g_cq_hold[q], in memory shared with the parent) stands for a buffer stopped at a
 * WAIT_REG_MEM: its labels read 0 and its fence does not signal until the hold is lifted.
 */
static uint32_t g_cq_labels[AGC_CQ_END][AGC_MAX_MARKS];
static volatile int *g_cq_hold;         /* AGC_CQ_END flags, shared */
static int f_cq_preamble(uint32_t q, struct agc_ib *ib) { *ib = (struct agc_ib){ 0xcafe00000ull + q, 16 }; return 0; }
static int f_cq_mark(uint32_t q, unsigned k, uint32_t v, struct agc_ib *ib)
{
	*ib = (struct agc_ib){ 0xdd0000000ull + q * 0x10000ull + k * 256u, v };
	return 0;
}
static uint32_t f_cq_label(uint32_t q, unsigned k) { return g_cq_hold[q] || k >= AGC_MAX_MARKS ? 0 : g_cq_labels[q][k]; }
static int f_cq_submit(uint32_t q, const struct agc_ib *ibs, unsigned n, uint64_t *seq)
{
	if (g_hang && g_hang->on && g_hang->refuse)
		return -5;
	uint64_t base = (uint64_t)(uintptr_t)g_arena;
	char line[512];
	int l = snprintf(line, sizeof line, "S%u:", q);
	for (unsigned i = 0; i < n; i++) {
		if (ibs[i].va == 0xcafe00000ull + q)
			l += snprintf(line + l, sizeof line - l, " P");
		else if (ibs[i].va >= 0xdd0000000ull && ibs[i].va < 0xde0000000ull) {
			unsigned k = (unsigned)((ibs[i].va - 0xdd0000000ull - q * 0x10000ull) / 256u);
			l += snprintf(line + l, sizeof line - l, k < AGC_MAX_MARKS ? " M%u" : " M!%u", k);
			if (k < AGC_MAX_MARKS)          /* past the slots: never written */
				g_cq_labels[q][k] = ibs[i].dw;
		} else {
			l += snprintf(line + l, sizeof line - l, " R%u+%u", (unsigned)((ibs[i].va - base) / 4u), ibs[i].dw);
		}
	}
	pthread_mutex_lock(&g_loglock);
	size_t len = strlen(g_log);
	snprintf(g_log + len, 4096 - len, "%s | ", line);
	pthread_mutex_unlock(&g_loglock);
	if (g_hang && g_hang->on && g_hang->submit_ms) {        /* fix B: a submission in flight */
		struct timespec t = { 0, g_hang->submit_ms * 1000000L };
		nanosleep(&t, NULL);
	}
	*seq = q;
	return 0;
}
static int f_cq_wait(uint32_t q, uint64_t seq, uint64_t ns)
{
	if (g_hang && g_hang->on && g_hang->cq)
		return hang_wait(ns, g_hang->cq == 2 ? g_hang->cq_extra_ns : 0);
	struct timespec t0, t;
	clock_gettime(CLOCK_MONOTONIC, &t0);
	while (g_cq_hold[q]) {
		clock_gettime(CLOCK_MONOTONIC, &t);
		if ((uint64_t)(t.tv_sec - t0.tv_sec) * 1000000000ull + (uint64_t)t.tv_nsec - (uint64_t)t0.tv_nsec > ns)
			return 1;
		struct timespec s = { 0, 1000000 };
		nanosleep(&s, NULL);
	}
	logf_("W%llu ", seq, 0, 0);
	return 0;
}
static const struct agc_gpu_ops g_fake = { f_preamble, f_mark, f_label, f_submit, f_wait, NULL, NULL, NULL,
					   f_gate, f_open_gate, f_decompress, f_decompress_time,
					   f_cq_preamble, f_cq_mark, f_cq_label, f_cq_submit, f_cq_wait, NULL, NULL, NULL,
					   NULL, NULL, NULL };
/* the board today: no compute backend (step 3), every cq_* op null */
static const struct agc_gpu_ops g_fake_nocq = { f_preamble, f_mark, f_label, f_submit, f_wait, NULL, NULL, NULL,
						f_gate, f_open_gate, f_decompress, f_decompress_time, NULL, NULL, NULL, NULL, NULL,
						NULL, NULL, NULL, NULL, NULL, NULL };
static bool g_nocq;
/* the display buffer is busy for this many polls (-1: always) */
static int g_busy_polls;
/* no display buffer is a color target here (the scanout print is not tested off the board), except
 * g_slot_va when set (parts_gates): display buffer 0 of port 1, its metadata at g_slot_meta */
static uint64_t g_slot_va, g_slot_meta;
int ariel_videoout_slot_at(uint64_t va, int *handle, uint64_t *meta)
{
	if (!g_slot_va || va != g_slot_va)
		return -1;
	*handle = 1, *meta = g_slot_meta;
	return 0;
}
int ariel_videoout_buffer_busy(int handle, int index)
{
	if (!g_busy_polls)
		return 0;
	if (g_busy_polls > 0) {             /* a finite hold logs each poll; a hold forever none */
		g_busy_polls--;
		logf_("B%llu,%llu ", (unsigned)handle, (unsigned)index, 0);
	}
	return 1;
}
/* GPU time per frame (sdk/PROPOSAL-gpu-frame-time.md): the fake GPU's stamps, scripted (ns; 0 = not
 * written); the stamp IBs at 0xeee000000 (+1 the end's), logged S0 / S1 */
static bool g_stamps_on;
static uint64_t g_stamp_script[AGC_STAMPS];
static int f_stamp_ib(bool end, struct agc_ib *ib) { *ib = (struct agc_ib){ 0xeee000000ull + end, 4 }; return 0; }
/* when g_stamp_parts is set (a buffer cut by a wait carried on the CPU): the stamps of the job
 * submitted last, job k reading g_stamp_parts[k] (its last row past the end) */
static uint64_t (*g_stamp_parts)[AGC_STAMPS];
static unsigned g_stamp_nparts;
static uint64_t f_stamp(unsigned slot)
{
	if (slot >= AGC_STAMPS)
		return 0;
	if (g_stamp_parts && g_stamp_jobs)
		return g_stamp_parts[g_stamp_jobs - 1u < g_stamp_nparts ? g_stamp_jobs - 1u : g_stamp_nparts - 1u][slot];
	return g_stamp_script[slot];
}
static const struct agc_gpu_ops g_fake_st = { f_preamble, f_mark, f_label, f_submit, f_wait, NULL, NULL, NULL,
					      f_gate, f_open_gate, f_decompress, f_decompress_time,
					      f_cq_preamble, f_cq_mark, f_cq_label, f_cq_submit, f_cq_wait,
					      f_stamp_ib, f_stamp, NULL, NULL, NULL, NULL };
/*
 * The GL2 write-back (sdk/PROPOSAL-compute-queue/amendment-3.md): when g_wbf->on, the fake GPU has
 * the wb ops. A value another queue "left in the GL2" (g_wbf->hidden, not 0) reaches the label L
 * only at a write-back's hand-over, as the board showed (research/label-visibility-to-the-cpu.md);
 * each hand-over's time; its fence signals fence_us after it; refuse: every hand-over refused. In
 * memory shared with the forked child.
 * Amendment 4 (the system's own VM): vm 0, the fake has no wb_vm (amendment 3's fake, the queue
 * named is the held one); vm 1, wb_vm answers 0 (the VM made); vm -1, wb_vm answers -8 (not made).
 * title_blocked: run screen2's inference, a dependency of the title's VM holds every job of it, so
 * a write-back handed to the held queue's own context (a title queue or the graphics context)
 * neither shows the hidden value nor signals; one to AGC_WB_SYSTEM_VM does both. n_vm / n_own: the
 * hand-overs to the system's VM and to a context of the title's; look_vm / look_own: the fence
 * looks at each; vm_calls: wb_vm's calls.
 */
struct wb_fake {
	volatile int on, refuse, fence_us, vm, title_blocked;
	volatile uint64_t hidden;
	volatile unsigned n, refused, out, max_out, n_vm, n_own, look_vm, look_own, vm_calls;
	volatile uint64_t t0_ns, hidden_ns, at_ns[200];
	volatile uint32_t to[200];
};
static struct wb_fake *g_wbf;
static void label_set(bool wide, uint64_t v);
static uint64_t mono_ns(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
static int f_wb(uint32_t q, uint64_t *seq)
{
	if (g_wbf->refuse) {
		g_wbf->refused++;
		return -5;
	}
	logf_("WB%llu ", q, 0, 0);
	unsigned i = g_wbf->n;
	if (i < 200u) {
		g_wbf->at_ns[i] = mono_ns();
		g_wbf->to[i] = q;
	}
	g_wbf->n = i + 1u;
	if (q == AGC_WB_SYSTEM_VM)
		g_wbf->n_vm++;
	else
		g_wbf->n_own++;
	if (++g_wbf->out > g_wbf->max_out)
		g_wbf->max_out = g_wbf->out;
	if (g_wbf->hidden && (q == AGC_WB_SYSTEM_VM || !g_wbf->title_blocked))
		label_set(true, g_wbf->hidden);
	*seq = i + 1u;
	return 0;
}
static int f_wb_done(uint32_t q, uint64_t seq)
{
	if (q == AGC_WB_SYSTEM_VM)
		g_wbf->look_vm++;
	else
		g_wbf->look_own++;
	if (!seq || seq > 200u || mono_ns() - g_wbf->at_ns[seq - 1u] < (uint64_t)g_wbf->fence_us * 1000u)
		return 1;
	if (g_wbf->to[seq - 1u] != q)           /* a fence looked at on another context than its own */
		return -22;
	if (q != AGC_WB_SYSTEM_VM && g_wbf->title_blocked)
		return 1;
	g_wbf->out--;
	return 0;
}
static int f_wb_vm(void)
{
	g_wbf->vm_calls++;
	return g_wbf->vm > 0 ? 0 : -8;
}
static const struct agc_gpu_ops g_fake_wb = { f_preamble, f_mark, f_label, f_submit, f_wait, NULL, NULL, NULL,
					      f_gate, f_open_gate, f_decompress, f_decompress_time,
					      f_cq_preamble, f_cq_mark, f_cq_label, f_cq_submit, f_cq_wait, NULL, NULL, NULL,
					      f_wb, f_wb_done, NULL };
static const struct agc_gpu_ops g_fake_wb_vm = { f_preamble, f_mark, f_label, f_submit, f_wait, NULL, NULL, NULL,
						 f_gate, f_open_gate, f_decompress, f_decompress_time,
						 f_cq_preamble, f_cq_mark, f_cq_label, f_cq_submit, f_cq_wait, NULL, NULL, NULL,
						 f_wb, f_wb_done, f_wb_vm };
const struct agc_gpu_ops *ariel_agc_gpu(void)
{
	if (g_wbf && g_wbf->on)
		return g_wbf->vm ? &g_fake_wb_vm : &g_fake_wb;
	return g_stamps_on ? &g_fake_st : g_nocq ? &g_fake_nocq : &g_fake;
}
int sceVideoOutSubmitFlip(int handle, int index, int mode, int64_t arg)
{
	logf_("F%llu,%llu,%llu ", (unsigned)handle, (unsigned)index, (unsigned)mode);
	return 0;
}
/* the worker's flip: the same log, then the frame it carries (G title,extra,flags) when it has one */
int ariel_videoout_submit_flip_gpu(int handle, int index, int mode, int64_t arg, uint32_t gpu_ns, uint32_t extra_ns,
				   uint32_t gpu_flags)
{
	logf_("F%llu,%llu,%llu ", (unsigned)handle, (unsigned)index, (unsigned)mode);
	if (gpu_flags)
		logf_("G%llu,%llu,%llu ", gpu_ns, extra_ns, gpu_flags);
	return 0;
}
static int (*g_gpu_take)(uint32_t *gpu_ns, uint32_t *extra_ns);       /* the CPU flips' source, as videoout keeps it */
void ariel_videoout_gpu_source(int (*take)(uint32_t *gpu_ns, uint32_t *extra_ns)) { g_gpu_take = take; }
void ariel_agc_eop_interrupt(uint32_t queue, uint32_t context) { logf_("I%llu,%#llx ", queue, context, 0); }
void ariel_agc_eos_event(uint32_t queue) { logf_("E%llu ", queue, 0, 0); }   /* the end-of-submission event */

struct cb {
	uint32_t *bottom, *top, *cursor_up, *cursor_down;
	bool (*callback)(struct cb *cb, uint32_t dwords, void *user_data);
	void *user_data;
	uint32_t reserved_dw;
};
struct pair { uint32_t offset, value; };
uint32_t *sceAgcDcbSetUcRegistersIndirect(struct cb *buf, const volatile struct pair *regs, uint32_t count);
uint32_t *sceAgcDcbSetCxRegistersIndirect(struct cb *buf, const volatile struct pair *regs, uint32_t count);
uint32_t *sceAgcDcbSetIndexSize_0600(struct cb *buf, uint8_t indexSize, uint8_t cachePolicy, uint8_t obj);
uint32_t *sceAgcDcbSetNumInstances(struct cb *buf, uint32_t n);
uint32_t *sceAgcCbSetShRegisterRangeDirect(struct cb *buf, uint32_t offset, const uint32_t *values, uint32_t count);
uint32_t *sceAgcDcbDrawIndex(struct cb *buf, uint32_t count, const volatile void *index, uint64_t modifier);
uint32_t *sceAgcDcbPushMarker(struct cb *buf, const char *str, uint32_t color);
uint32_t *sceAgcDcbPopMarker(struct cb *buf);
uint32_t *sceAgcDcbEventWrite(struct cb *buf, uint8_t type, const volatile void *address);
uint32_t *sceAgcCbNop(struct cb *buf, uint32_t n);
uint32_t *sceAgcDcbWriteData(struct cb *buf, uint8_t dst, uint8_t cachePolicy, uint64_t address, const void *data,
			     uint32_t n, uint8_t increment, uint8_t confirm);
uint32_t *sceAgcCbReleaseMem(struct cb *buf, uint8_t action, uint16_t gcr, uint8_t dst, uint8_t cache_policy,
			     const volatile void *address, uint8_t data_sel, uint64_t data, uint16_t gds_offset,
			     uint16_t gds_size, uint8_t interrupt, uint32_t ctx_id);
uint32_t *sceAgcDcbWaitRegMem(struct cb *buf, uint8_t size, uint8_t compare, uint8_t operation, uint8_t policy,
			      const volatile void *address, uint64_t reference, uint64_t mask, uint32_t poll);
uint32_t *sceAgcDcbAcquireMem(struct cb *buf, uint8_t engine, uint32_t cb_db_op, uint32_t gcr,
			      const volatile void *base, uint64_t size, uint32_t poll_cycles);
uint32_t *sceAgcCbDispatch(struct cb *buf, uint32_t x, uint32_t y, uint32_t z, uint32_t modifier);
uint32_t *sceAgcDcbSetFlip(struct cb *buf, uint32_t handle, int32_t index, uint32_t mode, int64_t arg);
uint32_t *sceAgcDcbWaitUntilSafeForRendering(struct cb *buf, uint32_t handle, uint32_t index);
int sceAgcGetDataPacketPayloadAddress_0090(uint32_t **addr, uint32_t *cmd, int type);
int sceAgcWriteDataPatchSetAddressOrOffset(uint32_t *cmd, uint64_t address);
int sceAgcWaitRegMemPatchAddress(uint32_t *cmd, const volatile void *address);
int sceAgcQueueEndOfPipeActionPatchAddress(uint32_t *cmd, const volatile void *address);
uint32_t *sceAgcDcbSetCxRegisterDirect(struct cb *buf, struct pair reg);
uint32_t *sceAgcCbSetUcRegistersDirect(struct cb *buf, const volatile struct pair *regs, uint32_t n);
uint32_t *sceAgcDcbCopyData(struct cb *buf, uint8_t dst, uint8_t dcp, uint64_t daddr, uint8_t src, uint8_t scp,
			    uint64_t saddr, uint8_t item, uint8_t wc);
uint32_t *sceAgcCbCondWrite(struct cb *buf, uint32_t cmp, uint32_t space, const volatile void *waddr, uint32_t data,
			    const volatile void *paddr, uint32_t ref, uint32_t mask);
uint32_t *sceAgcDcbRewind(struct cb *buf, uint32_t state);
uint32_t *sceAgcCbBranch(struct cb *buf, uint8_t mode, uint8_t cmp, const volatile uint64_t *address, uint64_t mask,
			 uint64_t ref, uint8_t cp1, const volatile uint32_t *b1, uint32_t s1, uint8_t cp2,
			 const volatile uint32_t *b2, uint32_t s2);
void ariel_agc_submit_check(const uint32_t *p, uint32_t dw, unsigned *packets, unsigned *flips);
void ariel_agc_submit_drain(void);
struct agc_submit_packet { uint32_t *addr; uint32_t dw_num; uint8_t flags; uint8_t reserved[3]; };
int sceAgcDriverSubmitDcb(const struct agc_submit_packet *packet);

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

/* the buffer: [0, 2048) of the arena; the data it points at: [2048, 4096) */
static uint32_t *g_buf = g_arena;
static uint32_t g_dw;
static uint32_t *g_wd, *g_rm, *g_wt, *g_flip, *g_load;

static void build(bool patch, bool tail)
{
	memset(g_arena, 0, sizeof g_arena);
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = g_buf;
	c.top = c.cursor_down = g_buf + 2048;
	struct pair *uc = (struct pair *)(void *)(g_arena + 2048);
	uc[0] = (struct pair){ 0x25b, 0x8040 }, uc[1] = (struct pair){ 0x262, 0 };
	uc[2] = (struct pair){ 0x242, 4 }, uc[3] = (struct pair){ 0x248, 0xeee00000u };
	struct pair *cx = (struct pair *)(void *)(g_arena + 2056);
	cx[0] = (struct pair){ 0x203, 0 }, cx[1] = (struct pair){ 0x8f, 0 };
	uint16_t *index = (uint16_t *)(void *)(g_arena + 2064);
	static const uint32_t sh[12];
	sceAgcDcbPushMarker(&c, "Draw", 0);
	g_load = sceAgcDcbSetUcRegistersIndirect(&c, uc, 4);
	sceAgcDcbSetIndexSize_0600(&c, 0, 0, 0);
	sceAgcDcbSetNumInstances(&c, 1);
	sceAgcCbSetShRegisterRangeDirect(&c, 0x8c, sh, 12);
	sceAgcDcbDrawIndex(&c, 6, index, 0x40000000u);
	sceAgcDcbPopMarker(&c);
	sceAgcDcbEventWrite(&c, 0x10, NULL);
	uint32_t *nop = sceAgcCbNop(&c, 10);
	static const uint32_t zero;
	g_wd = sceAgcDcbWriteData(&c, 4, 0, 0, &zero, 1, 0, 1);
	g_rm = sceAgcCbReleaseMem(&c, 0x2d, 0, 1, 0, NULL, 1, 1, 0, 1, 0, 0);
	g_wt = sceAgcDcbWaitRegMem(&c, 0, 3, 0, 0, NULL, 1, 0xffffffffu, 400);
	if (patch) {
		uint32_t *pl;
		sceAgcGetDataPacketPayloadAddress_0090(&pl, nop, 0);
		uint64_t label = ((uint64_t)(uintptr_t)pl + 7u) & ~7ull;
		sceAgcWriteDataPatchSetAddressOrOffset(g_wd, label);
		sceAgcWaitRegMemPatchAddress(g_wt, (const void *)(uintptr_t)label);
		sceAgcQueueEndOfPipeActionPatchAddress(g_rm, (const void *)(uintptr_t)label);
	}
	sceAgcDcbAcquireMem(&c, 0, 0x7fc0, 0x300, (const void *)(uintptr_t)0x100, ~0ull, 400);
	sceAgcDcbSetCxRegistersIndirect(&c, cx, 2);
	sceAgcCbDispatch(&c, 4, 24, 1, 1);
	sceAgcCbReleaseMem(&c, 0x28, 0, 1, 0, g_arena + 2080, 3, 0, 0, 1, 0, 0);
	g_flip = sceAgcDcbSetFlip(&c, 1, 0, 3, (int64_t)0x8000000000000000ull);
	if (tail)       /* after the flip: a release with an interrupt, context 0x1234567 */
		sceAgcCbReleaseMem(&c, 0x28, 0, 1, 3, g_arena + 2084, 2, 0, 0, 1, 2, 0x1234567);
	g_dw = (uint32_t)(c.cursor_up - g_buf);
}

/* builds, applies one defect, walks in a child: its exit status (7 = stopped) */
static int stops(int defect)
{
	build(defect != 1, false);
	if (defect == 2)
		g_buf[g_dw++] = 0x80000000u;                        /* a type-2 word */
	if (defect == 3)
		g_load[3] = 0;                                      /* not OFFSET_AND_DATA */
	if (defect == 4)
		((struct pair *)(void *)(g_arena + 2048))[1].offset = 0x10000000u;  /* an interpolant descriptor */
	if (defect == 5)
		g_flip[2] = 2;                                      /* a closed port */
	if (defect == 6)
		g_dw -= 1;                                          /* the flip runs past the end */
	if (defect == 7)
		g_buf[g_dw++] = 0xc0023f00u, g_buf[g_dw++] = 0, g_buf[g_dw++] = 0, g_buf[g_dw++] = 0; /* an INDIRECT_BUFFER of zeros */
	if (defect == 8)
		g_rm[3] = 16;                                       /* a release into memory outside the arena */
	if (defect == 9)
		g_flip[0] |= 1u;                                    /* a predicated flip (sceAgcSetPacketPredication) */
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		unsigned packets, flips;
		ariel_agc_submit_check(g_buf, g_dw, &packets, &flips);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* submits the buffer with a tail through sceAgcDriverSubmitDcb in a child, against the fake GPU;
 * the child's log in g_log, its exit status returned */
static int submit_child(int wait_rc, int lost_mark)
{
	build(true, true);
	g_log[0] = 0;
	memset(g_labels, 0, sizeof g_labels);
	g_wait_rc = wait_rc;
	g_lost_mark = lost_mark;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		struct agc_submit_packet pk = { g_buf, g_dw, 0, { 0 } };
		freopen("/dev/null", "w", stdout);
		sceAgcDriverSubmitDcb(&pk);
		ariel_agc_submit_drain();
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* sceAgcDriverSubmitMultiDcbs in a child: case 0 [buf, null/0, buf], 1 count 0, 2 null arrays,
 * 3 [buf, null/5]; the number of buffers it submitted in g_multi_n, the exit status returned */
unsigned ariel_agc_submit_buffers(void);
int sceAgcDriverSubmitMultiDcbs(uint32_t *const *addrs, const uint32_t *sizes_dw, uint32_t count);
static unsigned *g_multi;
static unsigned g_multi_n;
static int multi_child(int which)
{
	build(true, true);
	g_log[0] = 0;
	memset(g_labels, 0, sizeof g_labels);
	g_wait_rc = 0;
	g_lost_mark = -1;
	*g_multi = 0;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		uint32_t *addrs[3] = { g_buf, NULL, g_buf };
		uint32_t sizes[3] = { g_dw, which == 3 ? 5u : 0u, g_dw };
		freopen("/dev/null", "w", stdout);
		unsigned before = ariel_agc_submit_buffers();
		if (which == 2)
			sceAgcDriverSubmitMultiDcbs(NULL, NULL, 2);
		else
			sceAgcDriverSubmitMultiDcbs(addrs, sizes, which == 1 ? 0 : 3);
		ariel_agc_submit_drain();
		*g_multi = ariel_agc_submit_buffers() - before;
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	g_multi_n = *g_multi;
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/*
 * GPU time per frame (sdk/PROPOSAL-gpu-frame-time.md 1A, 2A). The split first, fed numbers (ns of
 * the GPU counter): a gate whose pipe stood empty 2 us is left out, one the CP passed before the
 * work drained is counted once, the gap between two buffers is left out, the decompress pass is
 * the extra number, a missing stamp gives an unknown frame and an unknown next frame. Controls:
 * the wall span (option 1B, wall = true) counts the gate's wait; the pass not subtracted gives the
 * title the pass's time. Then the worker against the fake GPU with scripted stamps: a buffer with a
 * rendering wait and two flips; its IBs start with the start stamp and end with the end stamp.
 */
static bool frame_is(const struct agc_gpu_frame *f, uint64_t title, uint64_t extra, bool known)
{
	return f->title_ns == title && f->extra_ns == extra && f->known == known;
}

static void gpu_frame_time(void)
{
	struct agc_split s;
	struct agc_gpu_frame f1 = { 0 }, f2 = { 0 };
	bool c1, c2;

	/* start 1000, gate (3000 drained, 5000 passed), flip 9000, flip 12000, end 12500 */
	for (int wall = 0; wall < 2; wall++) {
		ariel_agc_split_init(&s);
		s.wall = wall;
		ariel_agc_split_start(&s, 1000);
		ariel_agc_split_gate(&s, 3000, 5000);
		c1 = ariel_agc_split_mark(&s, 9000, true, 0, true, &f1);
		c2 = ariel_agc_split_mark(&s, 12000, true, 0, true, &f2);
		ariel_agc_split_end(&s, 12500);
		if (!wall) {
			expect("GPU time: the gate's empty 2 us left out (frame 1 = 2000 + 4000 ns)",
			       c1 && frame_is(&f1, 6000, 0, true), 1);
			expect("GPU time: frame 2 from frame 1's mark (3000 ns)", c2 && frame_is(&f2, 3000, 0, true), 1);
			expect("GPU time: the buffer's tail (500 ns) finished, kept for the next flip",
			       s.done_ns == 500 && s.done_known && !s.busy_ns && s.known, 1);
		} else {
			g_checks++;
			if (frame_is(&f1, 6000, 0, true)) {
				printf("[bad] control: the wall span gave frame 1 the busy time\n");
				g_bad++;
			} else {
				printf("[agcsubmit] control: the wall span counts the gate's wait (frame 1 %" PRIu64
				       " ns, not 6000): seen\n", f1.title_ns);
			}
		}
	}
	/* the CP passed the gate (2500) before the work before it drained (3000): no wait, nothing twice */
	ariel_agc_split_init(&s);
	ariel_agc_split_start(&s, 1000);
	ariel_agc_split_gate(&s, 3000, 2500);
	c1 = ariel_agc_split_mark(&s, 9000, true, 0, true, &f1);
	expect("GPU time: a gate passed before the drain counts once (8000 ns)", c1 && frame_is(&f1, 8000, 0, true), 1);
	/* two buffers: 1000..2000 with no flip, then 10000, flip at 11000: the gap of 8000 out */
	ariel_agc_split_init(&s);
	ariel_agc_split_start(&s, 1000);
	ariel_agc_split_mark(&s, 1800, false, 0, true, &f1);
	ariel_agc_split_end(&s, 2000);
	ariel_agc_split_start(&s, 10000);
	c1 = ariel_agc_split_mark(&s, 11000, true, 0, true, &f1);
	expect("GPU time: an interrupt mark does not close the frame; the gap between buffers left out (2000 ns)",
	       c1 && frame_is(&f1, 2000, 0, true), 1);
	/* the decompress pass, 1500 of the 8000 before the flip's mark; the control does not subtract it */
	for (int ctl = 0; ctl < 2; ctl++) {
		ariel_agc_split_init(&s);
		ariel_agc_split_start(&s, 1000);
		c1 = ariel_agc_split_mark(&s, 9000, true, ctl ? 0 : 1500, true, &f1);
		if (!ctl) {
			expect("GPU time: the pass apart (title 6500, extra 1500)", c1 && frame_is(&f1, 6500, 1500, true), 1);
		} else {
			g_checks++;
			if (frame_is(&f1, 6500, 1500, true)) {
				printf("[bad] control: the pass not subtracted still gave title 6500\n");
				g_bad++;
			} else {
				printf("[agcsubmit] control: the pass not subtracted gives the title %" PRIu64 " ns: seen\n",
				       f1.title_ns);
			}
		}
	}
	ariel_agc_split_init(&s);
	ariel_agc_split_start(&s, 1000);
	c1 = ariel_agc_split_mark(&s, 9000, true, 0, false, &f1);
	expect("GPU time: the pass's time not read: the frame unknown", c1 && frame_is(&f1, 0, 0, false), 1);
	/* a missing mark stamp: that frame unknown, and the next (it starts at an unknown point) */
	ariel_agc_split_init(&s);
	ariel_agc_split_start(&s, 1000);
	c1 = ariel_agc_split_mark(&s, 0, true, 0, true, &f1);
	c2 = ariel_agc_split_mark(&s, 12000, true, 0, true, &f2);
	expect("GPU time: a missing stamp: unknown, not 0 ms; the next frame unknown too",
	       c1 && c2 && frame_is(&f1, 0, 0, false) && frame_is(&f2, 0, 0, false), 1);
	/* a stamp going back (another buffer's value): unknown */
	ariel_agc_split_init(&s);
	ariel_agc_split_start(&s, 5000);
	c1 = ariel_agc_split_mark(&s, 4000, true, 0, true, &f1);
	expect("GPU time: a stamp before the cursor: unknown", c1 && !f1.known, 1);

	/* a flip from the CPU (3A): before any buffer with stamps there is no GPU time at all; then two
	 * buffers with no flip (1000..3000, 5000..6000) and a third still running (8000, mark 8400)
	 * when the CPU flips: it takes the two finished ones (3000 ns), the running one goes to the
	 * next frame (its flip at 9000: 1000 ns). Control: the buffer's end not kept for the CPU flip */
	for (int ctl = 0; ctl < 2; ctl++) {
		ariel_agc_split_init(&s);
		s.nofold = ctl;
		bool none = !ariel_agc_split_cpu_flip(&s, &f1);
		ariel_agc_split_start(&s, 1000);
		ariel_agc_split_end(&s, 3000);
		ariel_agc_split_start(&s, 5000);
		ariel_agc_split_end(&s, 6000);
		ariel_agc_split_start(&s, 8000);
		ariel_agc_split_mark(&s, 8400, false, 0, true, &f2);
		c1 = ariel_agc_split_cpu_flip(&s, &f1);
		c2 = ariel_agc_split_mark(&s, 9000, true, 0, true, &f2);
		if (!ctl) {
			expect("GPU time: a CPU flip before any stamped buffer has no GPU time", none, 1);
			expect("GPU time: a CPU flip takes the buffers finished before it (3000 ns)",
			       c1 && frame_is(&f1, 3000, 0, true), 1);
			expect("GPU time: the buffer running at the CPU flip goes to the next frame (1000 ns)",
			       c2 && frame_is(&f2, 1000, 0, true), 1);
		} else {
			g_checks++;
			if (c1 && frame_is(&f1, 3000, 0, true)) {
				printf("[bad] control: the buffers' ends not kept still gave the CPU flip 3000 ns\n");
				g_bad++;
			} else {
				printf("[agcsubmit] control: the buffers' ends not kept give the CPU flip %" PRIu64 " ns: seen\n",
				       f1.title_ns);
			}
		}
	}
	/* a finished buffer with a stamp missing: the CPU flip's frame unknown, the next one known */
	ariel_agc_split_init(&s);
	ariel_agc_split_start(&s, 1000);
	ariel_agc_split_end(&s, 0);
	c1 = ariel_agc_split_cpu_flip(&s, &f1);
	ariel_agc_split_start(&s, 5000);
	ariel_agc_split_end(&s, 6000);
	c2 = ariel_agc_split_cpu_flip(&s, &f2);
	expect("GPU time: a CPU flip over a buffer with its end stamp missing: unknown; the next one 1000 ns",
	       c1 && frame_is(&f1, 0, 0, false) && c2 && frame_is(&f2, 1000, 0, true), 1);
	/* the values as the flip carries them: uint32 ns, saturated (4.29 s), ARIEL_FR_GPU when known */
	{
		uint32_t gn, gx, gf;
		struct agc_gpu_frame big = { 5000000000ull, 26000, true }, unk = { 0, 0, false };
		ariel_agc_gpu_frame_flip(&big, &gn, &gx, &gf);
		bool ok = gn == UINT32_MAX && gx == 26000 && gf == 1u;
		ariel_agc_gpu_frame_flip(&unk, &gn, &gx, &gf);
		expect("GPU time: the flip's values saturate at 4.29 s; an unknown frame carries no flag", ok && !gf && !gn, 1);
	}

	/* the worker: [nop 4, wait for buffer 2, nop 4, flip 0, nop 4, flip 1] with scripted stamps */
	uint32_t *w = g_arena + 3072;
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = w;
	c.top = c.cursor_down = w + 256;
	sceAgcCbNop(&c, 4);
	sceAgcDcbWaitUntilSafeForRendering(&c, 1, 2);
	sceAgcCbNop(&c, 4);
	sceAgcDcbSetFlip(&c, 1, 0, 3, 7);
	sceAgcCbNop(&c, 4);
	sceAgcDcbSetFlip(&c, 1, 1, 3, 8);
	uint32_t wdw = (uint32_t)(c.cursor_up - w);
	/* mode 2: the gate's stamps inverted (it was open: its top-of-pipe after stamp landed before the
	 * draws ahead of it retired): it held nothing, for the frame and for the buffer's place */
	for (int mode = 0; mode < 3; mode++) {
		const int missing = mode == 1, inverted = mode == 2;
		memset(g_stamp_script, 0, sizeof g_stamp_script);
		g_stamp_script[AGC_STAMP_START] = 1000;
		g_stamp_script[AGC_STAMP_GATE_BEFORE(0)] = inverted ? 5000 : 3000;
		g_stamp_script[AGC_STAMP_GATE_AFTER(0)] = inverted ? 3000 : 5000;
		g_stamp_script[AGC_STAMP_MARK(1)] = missing ? 0 : 9000;
		g_stamp_script[AGC_STAMP_MARK(2)] = 12000;
		g_stamp_script[AGC_STAMP_END] = 12500;
		g_log[0] = 0;
		memset(g_labels, 0, sizeof g_labels);
		g_wait_rc = 0;
		g_lost_mark = -1;
		g_busy_polls = 0;
		g_stamps_on = true;
		fflush(stdout);
		pid_t p = fork();
		if (p == 0) {
			struct agc_submit_packet pk = { w, wdw, 0, { 0 } };
			freopen("/dev/null", "w", stdout);
			sceAgcDriverSubmitDcb(&pk);
			ariel_agc_submit_drain();
			struct agc_gpu_frame fr[4];
			unsigned n = ariel_agc_submit_gpu_frames(fr, 4);
			for (unsigned i = 0; i < n; i++)
				logf_("T%llu,%llu,%llu ", fr[i].title_ns, fr[i].extra_ns, fr[i].known);
			/* then the title flips from the CPU: the buffer's tail after flip 1 (12000..12500) */
			uint32_t gn = 0, gx = 0;
			int known = g_gpu_take ? g_gpu_take(&gn, &gx) : -2;
			logf_("C%llu,%llu,%llu ", (unsigned long long)(known + 2), gn, gx);
			/* the buffer's GPU time at its place: 12500 - 1000 less the gate's 5000 - 3000 */
			uint32_t pl_ns = 0;
			unsigned pl_unk = 0, pl_frames = 0, pl_n = ariel_agc_submit_place(0, &pl_ns, &pl_unk, &pl_frames);
			logf_("P%llu,%llu,%llu,", pl_n, pl_ns, pl_unk);
			logf_("%llu ", pl_frames, 0, 0);
			_exit(0);
		}
		g_stamps_on = false;
		int st = 0;
		waitpid(p, &st, 0);
		int rc = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
		/* C3: the source answered 1 (known; logged + 2) */
		/* P: place 1 holds the one buffer, 9,500 ns (the gate's 2,000 taken out; not 11,500), none unknown,
		 * mark 1's stamp missing does not touch it
		 * (the place's frames: the buffer's two flips and the CPU flip after them) */
		const char *want = missing    ? "T0,0,0 T0,0,0 C3,500,0 P1,9500,0,3 "
				   : inverted ? "T8000,0,1 T3000,0,1 C3,500,0 P1,11500,0,3 "
					      : "T6000,0,1 T3000,0,1 C3,500,0 P1,9500,0,3 ";
		const char *frames = strstr(g_log, "T");
		/* each flip carries its frame (G title,extra,ARIEL_FR_GPU); an unknown one none */
		bool carried = missing ? strstr(g_log, "F1,0,3 F1,1,3 W") != NULL     /* (G0 is the gate's IB) */
				       : strstr(g_log, inverted ? "F1,0,3 G8000,0,1 " : "F1,0,3 G6000,0,1 ") &&
					 strstr(g_log, "F1,1,3 G3000,0,1 ");
		g_checks++;
		if (rc || strncmp(g_log, "S0 P ", 5) || !strstr(g_log, " S1 | ") || !frames || strcmp(frames, want) ||
		    !carried) {
			printf("[bad] GPU time, the worker%s: exit %d, got \"%s\", want the stamps' IBs first and last, each "
			       "flip with its frame and \"%s\"\n", missing ? " (mark 1's stamp missing)" : inverted ? " (the gate's stamps inverted)" : "", rc, g_log, want);
			g_bad++;
		} else {
			printf("[agcsubmit] GPU time, the worker%s: %s\n", missing ? " (mark 1's stamp missing)" : inverted ? " (the gate's stamps inverted)" : "", g_log);
		}
	}
}

static void *submit_thread(void *arg)
{
	(void)arg;
	struct agc_submit_packet pk = { g_buf, g_dw, 0, { 0 } };
	sceAgcDriverSubmitDcb(&pk);
	ariel_agc_submit_drain();
	return NULL;
}

/* ---- the title's initial context in the system preamble (research/clean-room/agc-defaults.md section 7) */

/* the registers the data file marks (column initial_ctx), as addresses */
#define INIT_REGS 92u
static uint32_t g_init_regs[INIT_REGS];
static unsigned init_regs(void)
{
	unsigned n = 0;
	tsv_load();
	for (unsigned i = 0; i < g_tsv_n; i++)
		if (g_tsv[i].initial) {
			if (n < INIT_REGS)
				g_init_regs[n] = 0x28000u + 4u * g_tsv[i].offset;
			n++;
		}
	return n;
}

/* in the table, but Ariel's choice (section 7, rule 2), so not written: DB_COUNT_CONTROL, PA_SC_MODE_CNTL_1 */
static const uint32_t k_not_written[] = { 0x28004u, 0x28A4Cu };

/* the value the v11 table's context groups give a register; -1 when absent or given two values */
static int64_t v11_value(uint32_t reg)
{
	int64_t v = -1;
	uint32_t off = (reg - 0x28000u) / 4;
	for (unsigned i = 0; i < agc_defaults_v11_primary_count; i++) {
		const struct agc_def_group *gr = &agc_defaults_v11_primary[i];
		if (gr->space != 0)
			continue;
		for (unsigned r = 0; r < gr->count; r++) {
			if (gr->regs[r].offset != off)
				continue;
			if (v >= 0 && v != gr->regs[r].value)
				return -1;
			v = gr->regs[r].value;
		}
	}
	return v;
}

/* the context writes after CLEAR_STATE in a recorded preamble: address and value of each, in order */
static uint32_t g_wr_reg[1024], g_wr_val[1024];
static int preamble_writes(const uint32_t *w, unsigned n)
{
	unsigned nw = 0;
	bool cleared = false;
	for (unsigned i = 0; i < n;) {
		uint32_t h = w[i];
		if (h >> 30 != 3u)
			return -1;
		unsigned op = (h >> 8) & 0xFFu, body = ((h >> 16) & 0x3FFFu) + 1u;
		if (i + 1 + body > n)
			return -1;
		if (op == PM4_OP_CLEAR_STATE)
			cleared = true;
		else if (op == PM4_OP_SET_CONTEXT_REG && cleared)
			for (unsigned k = 1; k < body; k++) {
				if (nw == sizeof g_wr_reg / sizeof g_wr_reg[0])
					return -1;
				g_wr_reg[nw] = 0x28000u + 4u * (w[i + 1] & 0xFFFFu) + 4u * (k - 1);
				g_wr_val[nw++] = w[i + 1 + k];
			}
		i += 1 + body;
	}
	return (int)nw;
}

/* mismatches between the writes and the expected {reg, value} list: each expected register written
 * exactly once with its value, each of k_not_written not at all */
static unsigned init_mismatches(unsigned nw, const uint32_t *regs, const int64_t *vals, unsigned n, bool print)
{
	unsigned bad = 0;
	for (unsigned e = 0; e < n; e++) {
		unsigned seen = 0, same = 0;
		for (unsigned i = 0; i < nw; i++)
			if (g_wr_reg[i] == regs[e]) {
				seen++;
				same += vals[e] >= 0 && g_wr_val[i] == (uint32_t)vals[e];
			}
		if (seen != 1 || same != 1) {
			bad++;
			if (print)
				printf("[bad] initial context: %#x written %u times, %u with the v11 value %#llx\n", regs[e],
				       seen, same, (long long)vals[e]);
		}
	}
	for (unsigned e = 0; e < sizeof k_not_written / sizeof k_not_written[0]; e++)
		for (unsigned i = 0; i < nw; i++)
			if (g_wr_reg[i] == k_not_written[e]) {
				bad++;
				if (print)
					printf("[bad] initial context: %#x (Ariel's choice) written\n", k_not_written[e]);
			}
	return bad;
}

static void initial_context(void)
{
	static uint32_t mem[2048];
	struct ariel_alloc a = { .va = 0x100000u, .cpu = mem, .size = sizeof mem };
	struct ariel_gfx_device g = { .num_se = 2, .sa_per_se = 2, .num_cu = 24, .min_good_cu_per_sa = 6,
				      .num_rb = 4, .pc_lines = 1024 };
	struct ariel_cmdbuf cb;
	unsigned n = init_regs();
	expect("initial context: the data file marks 92 registers", n, INIT_REGS);
	if (n != INIT_REGS)
		return;
	int64_t vals[INIT_REGS];
	unsigned absent = 0;
	for (unsigned e = 0; e < n; e++)
		absent += (vals[e] = v11_value(g_init_regs[e])) < 0;
	expect("initial context: each of the 92 has one value in the v11 table", absent, 0);

	ariel_cmd_begin(&cb, &a);
	expect("initial context: the system preamble records", ariel_cmd_gfx_system_preamble(&cb, &g, NULL), 1);
	int nw = preamble_writes(mem, cb.cdw);
	expect("initial context: the preamble's packets walk to its end", nw > 0, 1);
	if (nw <= 0)
		return;
	expect("initial context: the 92 written once with the v11 value, the two not",
	       init_mismatches((unsigned)nw, g_init_regs, vals, n, true), 0);

	/* control: the expected list with one value changed is exactly one mismatch */
	int64_t changed[INIT_REGS];
	memcpy(changed, vals, sizeof changed);
	for (unsigned e = 0; e < n; e++)
		if (g_init_regs[e] == 0x28808u)
			changed[e] ^= 0x10;     /* CB_COLOR_CONTROL 0x00cc0010 -> 0x00cc0000 */
	expect("initial context control: one changed value is one mismatch",
	       init_mismatches((unsigned)nw, g_init_regs, changed, n, false), 1);

	/* control: one of the two registers left alone, written, is one mismatch */
	g_wr_reg[nw] = k_not_written[1], g_wr_val[nw] = 0;
	expect("initial context control: a register Ariel chose, written, is one mismatch",
	       init_mismatches((unsigned)nw + 1, g_init_regs, vals, n, false), 1);

	/* the SDK's own default state is without it: viewport 15's scales and z max, which only the
	 * initial context writes, are not written there */
	ariel_cmd_begin(&cb, &a);
	expect("initial context: the SDK default state records", ariel_cmd_gfx_default_state(&cb, &g), 1);
	nw = preamble_writes(mem, cb.cdw);
	unsigned vp15 = 0;
	for (int i = 0; i < nw; i++)
		vp15 += g_wr_reg[i] == 0x285A4u || g_wr_reg[i] == 0x285ACu || g_wr_reg[i] == 0x285B4u ||
			g_wr_reg[i] == 0x2834Cu;
	expect("initial context: not in the SDK default state (viewport 15 unwritten)", vp15, 0);
	printf("[agcsubmit] initial context: 92 registers at the v11 table's values after CLEAR_STATE, the "
	       "two Ariel chose left alone; the SDK default state without them\n");
}

/* ARIEL_DIAG_HTILE (agc_submit.c, a diagnosis): the build's second context pair made DB_Z_INFO
 * (dword 0x10) with TILE_SURFACE_ENABLE, or DB_HTILE_SURFACE (0x2af) */
static int diag_child(const char *value)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		setenv("ARIEL_DIAG_HTILE", value, 1);
		unsigned packets, flips;
		ariel_agc_submit_check(g_buf, g_dw, &packets, &flips);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/*
 * ARIEL_AGC_NOP_DRAWS (agc_submit.c, a diagnosis): a 20-dword buffer with three draws, at dwords 1
 * (DRAW_INDEX_AUTO, 3 dwords), 4 (DRAW_INDEX_INDIRECT_MULTI, 10 dwords, PREDICATE set) and 14
 * (DRAW_INDEX_2, 6 dwords); mesa sid.h PKT3_DRAW_INDEX_AUTO 0x2D, PKT3_DRAW_INDEX_INDIRECT_MULTI
 * 0x38, PKT3_DRAW_INDEX_2 0x27, PKT3_NOP 0x10. The variable is read once, so each case is a child.
 * The child's answer: bits 0-1 the draws replaced, 4 the first draw's header changed, 8 the middle
 * one is PKT3(PKT3_NOP, 8, 0), 16 the last one's header changed, 32 another word changed, 64 the
 * middle header changed.
 */
static int nop_draws_child(const char *value)
{
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		uint32_t b[20], was[20];
		for (unsigned i = 0; i < 20; i++)
			b[i] = 0x1000u + i;
		b[0] = 0xffff1000u;
		b[1] = 0xc0012d00u;
		b[4] = 0xc0083801u;
		b[14] = 0xc0042700u;
		memcpy(was, b, sizeof was);
		if (value)
			setenv("ARIEL_AGC_NOP_DRAWS", value, 1);
		else
			unsetenv("ARIEL_AGC_NOP_DRAWS");
		int r = (int)ariel_agc_nop_draws(b, 20, 1) & 3;
		r |= (b[1] != was[1]) << 2 | (b[4] == 0xc0081000u) << 3 | (b[14] != was[14]) << 4 | (b[4] != was[4]) << 6;
		for (unsigned i = 0; i < 20; i++)
			if (i != 1 && i != 4 && i != 14 && b[i] != was[i])
				r |= 32;
		fflush(stdout);
		_exit(r);
	}
	int st = 0;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void nop_draws(void)
{
	expect("nop draws: the range over the middle draw: one NOP of the same length, the rest untouched",
	       nop_draws_child("4:4:20"), 1 | 8 | 64);
	expect("nop draws: both ends inclusive: the first two draws", nop_draws_child("1:4:20"), 2 | 4 | 8 | 64);
	expect("nop draws, control: the variable unset, nothing changes", nop_draws_child(NULL), 0);
	expect("nop draws, control: fewer dwords than MIN_DWORDS, nothing changes", nop_draws_child("4:4:21"), 0);
	expect("nop draws, control: fewer dwords than the default 30000, nothing changes", nop_draws_child("4:4"), 0);
	expect("nop draws, control: a range with no draw's header, nothing changes", nop_draws_child("5:13:20"), 0);
	expect("nop draws, control: a malformed value is ignored (LO > HI)", nop_draws_child("14:1:20"), 0);
	expect("nop draws, control: a malformed value is ignored (hexadecimal)", nop_draws_child("0x1:20:20"), 0);
	expect("nop draws, control: a malformed value is ignored (trailing text)", nop_draws_child("0:19:20:"), 0);
	printf("[agcsubmit] ARIEL_AGC_NOP_DRAWS: the draws in the range become NOPs of the same length; unset, a "
	       "short buffer, an empty range and malformed values change nothing\n");
}

/* a title's Z_ORDER RE_Z (sdk/PROPOSAL-db-shader-control-rez.md): DB_SHADER_CONTROL is context offset 0x203 */
extern unsigned ariel_agc_submit_check_rez;
static void rez_rule(void)
{
	struct pair *cx = (struct pair *)(void *)(g_arena + 2056);
	unsigned packets, flips;

	unsetenv("ARIEL_AGC_REZ");
	build(true, false);
	cx[1] = (struct pair){ 0x203, 0x60u };                          /* RE_Z, KILL_ENABLE: title F's value */
	unsigned before = ariel_agc_submit_check_rez;
	ariel_agc_submit_check(g_buf, g_dw, &packets, &flips);
	expect("rez: RE_Z with KILL_ENABLE becomes EARLY_Z_THEN_LATE_Z, KILL_ENABLE kept", cx[1].value, 0x50u);
	expect("rez: one value counted", ariel_agc_submit_check_rez - before, 1);
	cx[1] = (struct pair){ 0x203, 0x8a20u };                        /* RE_Z among other fields */
	ariel_agc_submit_check(g_buf, g_dw, &packets, &flips);
	expect("rez: only Z_ORDER changes, the other fields kept", cx[1].value, 0x8a10u);
	/* controls: the other three orders and another register stay */
	before = ariel_agc_submit_check_rez;
	static const uint32_t stay[] = { 0x00u, 0x10u, 0x30u, 0x40u, 0x70u };
	unsigned kept = 0;
	for (unsigned i = 0; i < sizeof stay / sizeof stay[0]; i++) {
		cx[1] = (struct pair){ 0x203, stay[i] };
		ariel_agc_submit_check(g_buf, g_dw, &packets, &flips);
		kept += cx[1].value == stay[i];
	}
	expect("rez, control: LATE_Z, EARLY_Z_THEN_LATE_Z and EARLY_Z_THEN_RE_Z untouched", kept, 5);
	cx[1] = (struct pair){ 0x202, 0x60u };                          /* the register before it */
	ariel_agc_submit_check(g_buf, g_dw, &packets, &flips);
	expect("rez, control: 0x60 in another register untouched", cx[1].value, 0x60u);
	expect("rez, control: nothing counted for them", ariel_agc_submit_check_rez - before, 0);
	printf("[agcsubmit] a title's Z_ORDER RE_Z becomes EARLY_Z_THEN_LATE_Z in its register array; the other "
	       "orders and registers stay\n");
}

static void htile_diag(void)
{
	struct pair *cx = (struct pair *)(void *)(g_arena + 2056);
	const uint32_t z = DB_Z_INFO_TILE_SURFACE_ENABLE | 0x43u;      /* 32_FLOAT, a swizzle mode */
	unsigned packets, flips;

	/* control: without the key the title's value stays */
	build(true, false);
	cx[1] = (struct pair){ 0x10, z };
	unsetenv("ARIEL_DIAG_HTILE");
	ariel_agc_submit_check(g_buf, g_dw, &packets, &flips);
	expect("diag htile, control: no key, DB_Z_INFO untouched", cx[1].value, z);
	expect("diag htile, control: no key, nothing counted", ariel_agc_submit_check_htile, 0);

	setenv("ARIEL_DIAG_HTILE", "off", 1);
	ariel_agc_submit_check(g_buf, g_dw, &packets, &flips);
	expect("diag htile off: TILE_SURFACE_ENABLE cleared, the rest kept", cx[1].value, 0x43u);
	expect("diag htile off: one value counted", ariel_agc_submit_check_htile, 1);
	ariel_agc_submit_check(g_buf, g_dw, &packets, &flips);
	expect("diag htile off: the same array again, nothing left to clear", ariel_agc_submit_check_htile, 0);
	cx[1] = (struct pair){ 0x11, z };                               /* DB_STENCIL_INFO's offset */
	ariel_agc_submit_check(g_buf, g_dw, &packets, &flips);
	expect("diag htile off: bit 29 of another register kept", cx[1].value, z);
	unsetenv("ARIEL_DIAG_HTILE");

	build(true, false);
	expect("diag htile: another value stops", diag_child("on"), 7);
	expect("diag htile: the retired \"pipe-aligned\" stops", diag_child("pipe-aligned"), 7);
	expect("diag htile, control: \"off\" does not stop", diag_child("off"), 0);
}

/* ---- the internal register defaults after the preamble (sdk/PROPOSAL-htile-surface.md 2B, 3A and
 * amendment 1: A1 A, A2 A, A3 A) */

/* every SET_CONTEXT_REG, SET_SH_REG and SET_UCONFIG_REG(_INDEX) write of a buffer, in order, as the
 * register's byte address (context from 0x28000, SH from 0xB000, uconfig from 0x30000; the packets'
 * offset field is the low 16 bits of the first body dword, sid.h) and its value */
static int reg_writes(const uint32_t *w, unsigned n)
{
	unsigned nw = 0;
	for (unsigned i = 0; i < n;) {
		uint32_t h = w[i];
		if (h >> 30 != 3u)
			return -1;
		unsigned op = (h >> 8) & 0xFFu, body = ((h >> 16) & 0x3FFFu) + 1u;
		if (i + 1 + body > n)
			return -1;
		uint32_t base = op == PM4_OP_SET_CONTEXT_REG ? 0x28000u :
				op == PM4_OP_SET_SH_REG ? 0xB000u :
				op == PM4_OP_SET_UCONFIG_REG || op == PM4_OP_SET_UCONFIG_REG_INDEX ? 0x30000u : 0u;
		if (base)
			for (unsigned k = 1; k < body; k++) {
				if (nw == sizeof g_wr_reg / sizeof g_wr_reg[0])
					return -1;
				g_wr_reg[nw] = base + 4u * (w[i + 1] & 0xFFFFu) + 4u * (k - 1);
				g_wr_val[nw++] = w[i + 1 + k];
			}
		i += 1 + body;
	}
	return (int)nw;
}

/* the registers of a version's internal groups, from the tables at test time, in the order the
 * system writes them: bank 0, then 1, then 2 (bank 3 never); `banks` a mask of the banks taken;
 * compute: only the COMPUTE_* SH ones (offsets 0x200-0x27f, gfx10.json) */
static unsigned internal_list(const struct agc_def_group *g, unsigned n, unsigned banks, bool compute, uint32_t *regs,
			      int64_t *vals)
{
	static const uint32_t k_base[3] = { 0x28000u, 0xB000u, 0x30000u };
	unsigned k = 0;
	for (unsigned b = 0; b < 3; b++)
		for (unsigned i = 0; i < n; i++)
			if (g[i].space == b && (banks >> b & 1u))
				for (unsigned r = 0; r < g[i].count; r++) {
					uint32_t off = g[i].regs[r].offset;
					if (compute && (b != 1 || off < 0x200u || off >= 0x280u))
						continue;
					regs[k] = k_base[b] + 4u * off;
					vals[k++] = g[i].regs[r].value;
				}
	return k;
}

/* mismatches: each expected register's LAST write holds the expected value and comes after every
 * write of the preamble's own (index >= first) */
static unsigned internal_mismatches(unsigned nw, unsigned first, const uint32_t *regs, const int64_t *vals, unsigned n,
				    bool print)
{
	unsigned bad = 0;
	for (unsigned e = 0; e < n; e++) {
		int last = -1;
		for (unsigned i = 0; i < nw; i++)
			if (g_wr_reg[i] == regs[e])
				last = (int)i;
		if (last < (int)first || g_wr_val[last] != (uint32_t)vals[e]) {
			bad++;
			if (print)
				printf("[bad] internal defaults: %#x last written at %d with %#x, expected %#llx\n", regs[e],
				       last, last >= 0 ? g_wr_val[last] : 0u, (long long)vals[e]);
		}
	}
	return bad;
}

static void internal_defaults(void)
{
	static uint32_t mem[2048];
	struct ariel_alloc a = { .va = 0x100000u, .cpu = mem, .size = sizeof mem };
	struct ariel_gfx_device g = { .num_se = 2, .sa_per_se = 2, .num_cu = 24, .min_good_cu_per_sa = 6,
				      .num_rb = 4, .pc_lines = 1024 };
	struct ariel_cmdbuf cb;
	/* context, SH, uconfig, and the COMPUTE_* SH among them (amendment 1, A3) */
	static const struct { int version; unsigned cx, sh, uc, cs; } k_ver[] = {
		{ 8, 4, 15, 0, 9 }, { 10, 9, 15, 1, 9 }, { 11, 8, 12, 1, 8 }, { 12, 9, 15, 1, 9 },
		{ 13, 8, 12, 1, 8 } };
	char what[160];
	unsigned kn[3];

	/* the preambles alone: how many register writes each makes (the internal ones come after) */
	ariel_cmd_begin(&cb, &a);
	ariel_cmd_gfx_system_preamble(&cb, &g, NULL);
	int base = reg_writes(mem, cb.cdw);
	expect("internal defaults: the graphics preamble alone walks", base > 0, 1);
	ariel_cmd_begin(&cb, &a);
	ariel_cmd_compute_system_preamble(&cb, &g);
	int cbase = reg_writes(mem, cb.cdw);
	expect("internal defaults: the compute preamble alone walks", cbase > 0, 1);
	if (base <= 0 || cbase <= 0)
		return;

	for (unsigned v = 0; v < sizeof k_ver / sizeof k_ver[0]; v++) {
		int ver = k_ver[v].version;
		unsigned n;
		const struct agc_def_group *gr = agc_internal_groups(ver, &n);
		uint32_t regs[48];
		int64_t vals[48];
		unsigned m = internal_list(gr, n, 7u, false, regs, vals);
		unsigned want = k_ver[v].cx + k_ver[v].sh + k_ver[v].uc;
		snprintf(what, sizeof what, "internal defaults v%d: %u context, %u SH, %u uconfig registers in the table",
			 ver, k_ver[v].cx, k_ver[v].sh, k_ver[v].uc);
		expect(what, internal_list(gr, n, 1u, false, regs, vals) == k_ver[v].cx &&
			     internal_list(gr, n, 2u, false, regs, vals) == k_ver[v].sh &&
			     internal_list(gr, n, 4u, false, regs, vals) == k_ver[v].uc, 1);
		m = internal_list(gr, n, 7u, false, regs, vals);

		/* the graphics ring: every bank's register after the graphics preamble */
		ariel_cmd_begin(&cb, &a);
		ariel_cmd_gfx_system_preamble(&cb, &g, NULL);
		int k = ariel_agc_internal_regs(&cb, ver, false, kn);
		snprintf(what, sizeof what, "internal defaults v%d: that many written, by bank", ver);
		expect(what, k == (int)want && kn[0] == k_ver[v].cx && kn[1] == k_ver[v].sh && kn[2] == k_ver[v].uc, 1);
		int nw = reg_writes(mem, cb.cdw);
		snprintf(what, sizeof what, "internal defaults v%d: each one last written after the graphics preamble, "
			 "with the table's value", ver);
		expect(what, nw == base + k ? internal_mismatches((unsigned)nw, (unsigned)base, regs, vals, m, true) : 99u,
		       0);
		int64_t hs = -1;
		for (unsigned e = 0; e < m; e++)
			if (regs[e] == 0x28ABCu)        /* R_DB_HTILE_SURFACE */
				hs = vals[e];
		if (ver == 8) {
			/* title H's version: the same internal DB_HTILE_SURFACE as version 10 */
			expect("internal defaults v8: DB_HTILE_SURFACE 0x00040000 among them", hs, 0x40000);
		} else if (ver == 10) {
			expect("internal defaults v10: DB_HTILE_SURFACE 0x00040000 among them", hs, 0x40000);
			/* control: the list with DB_HTILE_SURFACE = RADV's 0x00040002 is exactly one mismatch */
			int64_t changed[48];
			memcpy(changed, vals, sizeof changed);
			for (unsigned e = 0; e < m; e++)
				if (regs[e] == 0x28ABCu)
					changed[e] = 0x40002;
			expect("internal defaults control: DB_HTILE_SURFACE 0x40002 expected is one mismatch",
			       internal_mismatches((unsigned)nw, (unsigned)base, regs, changed, m, false), 1);
			/* control (amendment 1): COMPUTE_DISPATCH_TUNNEL (SH 0x27d, RADV's 0 in the table) with
			 * 1 expected is exactly one mismatch */
			memcpy(changed, vals, sizeof changed);
			unsigned found = 0;
			for (unsigned e = 0; e < m; e++)
				if (regs[e] == 0xB000u + 4u * 0x27du)
					changed[e] = 1, found++;
			expect("internal defaults control: DISPATCH_TUNNEL 1 expected is one mismatch",
			       found == 1 ? internal_mismatches((unsigned)nw, (unsigned)base, regs, changed, m, false) : 99u,
			       1);
			/* control: the order check sees a write that is not after the cut (every write placed
			 * "before" a cut at the end) */
			snprintf(what, sizeof what, "internal defaults control: a cut past the last write, all %u mismatch",
				 m);
			expect(what, internal_mismatches((unsigned)nw, (unsigned)nw, regs, vals, m, false), m);
			/* control (amendment 1): the walk cut after the preamble's own writes finds every SH and
			 * uconfig register that differs from the table: SE2, SE3 (0) and the 7 the preamble
			 * never writes (the 4 checksums, RSRC4_GS, RSRC4_HS, GE_PC_ALLOC) */
			uint32_t sr[48];
			int64_t sv[48];
			unsigned sm = internal_list(gr, n, 6u, false, sr, sv);
			expect("internal defaults control: the graphics preamble alone, 9 of the 16 SH and uconfig "
			       "registers differ", internal_mismatches((unsigned)base, 0, sr, sv, sm, false), 9);
		} else if (ver == 12) {
			/* title E's version: version 10's internal groups (agc_defaults.h agc_internal_groups) */
			expect("internal defaults v12: DB_HTILE_SURFACE 0x00040000 among them", hs, 0x40000);
		} else {
			snprintf(what, sizeof what, "internal defaults v%d: DB_HTILE_SURFACE in the public depth group "
				 "instead (not internal)", ver);
			expect(what, hs, -1);
		}

		/* a compute queue: only the COMPUTE_* SH registers, after the compute preamble */
		uint32_t cr[48];
		int64_t cv[48];
		unsigned cm = internal_list(gr, n, 2u, true, cr, cv);
		snprintf(what, sizeof what, "internal defaults v%d: %u COMPUTE_* SH registers in the table", ver,
			 k_ver[v].cs);
		expect(what, cm, k_ver[v].cs);
		ariel_cmd_begin(&cb, &a);
		ariel_cmd_compute_system_preamble(&cb, &g);
		k = ariel_agc_internal_regs(&cb, ver, true, kn);
		snprintf(what, sizeof what, "internal defaults v%d, compute queue: only those written", ver);
		expect(what, k == (int)cm && kn[0] == 0 && kn[1] == cm && kn[2] == 0, 1);
		nw = reg_writes(mem, cb.cdw);
		snprintf(what, sizeof what, "internal defaults v%d, compute queue: each one last written after the "
			 "compute preamble, with the table's value, and nothing else", ver);
		expect(what, nw == cbase + k ? internal_mismatches((unsigned)nw, (unsigned)cbase, cr, cv, cm, true) : 99u,
		       0);
		if (ver == 10) {
			/* control: the compute preamble alone differs in SE2, SE3 and the checksum it never
			 * writes */
			expect("internal defaults control: the compute preamble alone, 3 of the 9 differ",
			       internal_mismatches((unsigned)cbase, 0, cr, cv, cm, false), 3);
		}
	}

	/* no sceAgcInit (-1) and versions Ariel has no table for (7 and 9, around title H's 8): nothing
	 * written, on either queue */
	ariel_cmd_begin(&cb, &a);
	ariel_cmd_gfx_system_preamble(&cb, &g, NULL);
	expect("internal defaults: no sceAgcInit, none written", ariel_agc_internal_regs(&cb, -1, false, kn), 0);
	expect("internal defaults: version 7, none written", ariel_agc_internal_regs(&cb, 7, false, kn), 0);
	expect("internal defaults: version 9, none written", ariel_agc_internal_regs(&cb, 9, false, kn), 0);
	expect("internal defaults: no sceAgcInit, compute queue, none written",
	       ariel_agc_internal_regs(&cb, -1, true, kn), 0);
	expect("internal defaults: and the preamble unchanged", reg_writes(mem, cb.cdw), base);
	printf("[agcsubmit] internal defaults: context / SH / uconfig after the graphics preamble v8 4/15/0, "
	       "v10 9/15/1, v11 8/12/1 at the tables' values (DB_HTILE_SURFACE 0x00040000 for v8 and v10); "
	       "COMPUTE_* after the compute preamble v8 9, v10 9, v11 8; none without sceAgcInit or for 7 and 9\n");
}

/*
 * Lot 12b's packets (research/libSceAgc-spec/batch-1a-batch-3-lots-12a-12b.md, "Lot 12b"), appended to the built buffer with
 * Ariel's writers: SET_CONTEXT_REG, SET_UCONFIG_REG, COPY_DATA and COND_WRITE between memory in
 * the arena, and a valid REWIND pass; each defect stops (exit 7); the passing buffer is the
 * control of every stop.
 */
static uint64_t arena_at(unsigned dw) { return (uint64_t)(uintptr_t)(g_arena + dw); }

static void build_12b(int defect)
{
	build(true, false);
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = g_buf + g_dw;
	c.top = c.cursor_down = g_buf + 2048;
	static const struct pair uc[2] = { { 0x242, 4 }, { 0x243, 0 } };
	sceAgcDcbSetCxRegisterDirect(&c, (struct pair){ defect == 1 ? 0x400u : 0x8f, 0 });
	sceAgcCbSetUcRegistersDirect(&c, uc, 2);
	/* dst 10: DST_SEL 5 (memory); src 4: SRC_SEL 2 (TC_L2), both in the arena */
	sceAgcDcbCopyData(&c, defect == 2 ? 0 : 10, 0, arena_at(3002), 4, 0, defect == 3 ? 16u : arena_at(3000), 0, 1);
	sceAgcCbCondWrite(&c, defect == 4 ? 7u : 3u, defect == 5 ? 0u : 1u, g_arena + 3004, 1, g_arena + 3006, 0, ~0u);
	sceAgcDcbRewind(&c, defect == 6 ? 0u : 1u);
	if (defect == 7)
		sceAgcCbBranch(&c, 1, 3, (const volatile uint64_t *)(g_arena + 3008), ~0ull, 0, 0, g_arena + 3010, 4, 0,
			       g_arena + 3020, 4);
	g_dw = (uint32_t)(c.cursor_up - g_buf);
}

static int stops_12b(int defect)
{
	build_12b(defect);
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		unsigned packets, flips;
		ariel_agc_submit_check(g_buf, g_dw, &packets, &flips);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/*
 * The context-state operations (sceAgcDcbContextStateOp_0100, sdk/PROPOSAL-context-state.md C-A;
 * agc_submit.c "The context-state operations"), written with Ariel's own writer on the library's
 * memory (agc_private.h struct agc_ctx_mem, set here as sceAgcInit(13) would): the label and the
 * list at made-up system addresses outside the arena (not GPU-visible to the fake), the list's pairs
 * in plain memory (the walk must read them there). Each case in a child; 0 passes, 7 stops.
 */
uint32_t *sceAgcDcbContextStateOp_0100(struct cb *buf, uint32_t operation);
static uint32_t g_ctx_list[4] = { 0x203, 0, 0x8f, 0 };
static void ctx_setup(bool ready)
{
	ariel_agc_ctx.version = 13;
	ariel_agc_ctx.label_va = 0x7ff00010000ull;
	ariel_agc_ctx.list_va = 0x7ff00020000ull;
	ariel_agc_ctx.list_cpu = g_ctx_list;
	ariel_agc_ctx.count = 2;
	ariel_agc_ctx.ready = ready;
}

enum { CTX_PASS, CTX_PUSH_ALONE, CTX_PUSH_PUSH, CTX_POP_ALONE, CTX_ATOMIC_ELSEWHERE, CTX_CC_SHADOW, CTX_CC_PLAIN, CTX_CLEAR_5,
       CTX_CLEAR_3, CTX_NO_INIT, CTX_LIST_COUNT, CTX_NINE_PAIRS, CTX_NINE_PAIRS_CUT };

static void cb_at(struct cb *c, uint32_t *at, uint32_t n);
static void build_ctx(int which)
{
	memset(g_arena, 0, sizeof g_arena);
	ctx_setup(true);
	struct cb c;
	cb_at(&c, g_buf, 2048);
	uint16_t *index = (uint16_t *)(void *)(g_arena + 2064);
	uint32_t *w;
	switch (which) {
	case CTX_PASS:
	case CTX_ATOMIC_ELSEWHERE:
	case CTX_NO_INIT:
	case CTX_LIST_COUNT:
		w = sceAgcDcbContextStateOp_0100(&c, 3);
		sceAgcDcbDrawIndex(&c, 6, index, 0x40000000u);
		sceAgcDcbContextStateOp_0100(&c, 2);
		if (which == CTX_ATOMIC_ELSEWHERE)              /* op 3's ATOMIC_MEM on arena memory */
			w[15] = (uint32_t)arena_at(3000), w[16] = (uint32_t)(arena_at(3000) >> 32);
		if (which == CTX_LIST_COUNT)                    /* R's count one more than the list's */
			w[31] = 3;
		break;
	case CTX_PUSH_PUSH:
		sceAgcDcbContextStateOp_0100(&c, 3);
		/* fall through */
	case CTX_PUSH_ALONE:
		sceAgcDcbContextStateOp_0100(&c, 3);
		break;
	case CTX_POP_ALONE:
		sceAgcDcbContextStateOp_0100(&c, 2);
		break;
	case CTX_CC_SHADOW:
	case CTX_CC_PLAIN:
		/* CONTEXT_CONTROL (sid.h 0x28): 0 0x80018001 (the console's), or 0x80000000 0x80000000 (the
		 * kernel's and the SDK preamble's, amdgpu_gfx.c amdgpu_gfx_csb_preamble_start) */
		w = sceAgcCbNop(&c, 3);
		w[0] = 0xc0012800u;
		w[1] = which == CTX_CC_SHADOW ? 0 : 0x80000000u;
		w[2] = which == CTX_CC_SHADOW ? 0x80018001u : 0x80000000u;
		break;
	case CTX_CLEAR_5:
	case CTX_CLEAR_3:
		sceAgcDcbContextStateOp_0100(&c, which == CTX_CLEAR_5 ? 5u : 0x13u);
		break;
	case CTX_NINE_PAIRS:
	case CTX_NINE_PAIRS_CUT:
		/* 18 S blocks: past the 16 cuts a buffer may hold if S's RELEASE_MEM were cut */
		for (unsigned k = 0; k < 9; k++) {
			uint32_t *a = sceAgcDcbContextStateOp_0100(&c, 3), *b = sceAgcDcbContextStateOp_0100(&c, 2);
			if (which == CTX_NINE_PAIRS_CUT)        /* the context of a RELEASE_MEM that is not S's */
				a[12] = b[3 + 12] = 0x08100004u;
		}
		break;
	}
	g_dw = (uint32_t)(c.cursor_up - g_buf);
}

static int ctx_case(int which)
{
	build_ctx(which);
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		unsigned packets, flips;
		if (which == CTX_NO_INIT)
			ariel_agc_ctx.ready = false;
		ariel_agc_submit_check(g_buf, g_dw, &packets, &flips);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void context_state(void)
{
	unsigned packets = 0, flips = 0;
	expect("ctx: operation 3, a draw, operation 2 pass", ctx_case(CTX_PASS), 0);
	expect("ctx control: operation 3 alone passes", ctx_case(CTX_PUSH_ALONE), 0);
	expect("ctx: operation 3 twice (a push inside a push) stops", ctx_case(CTX_PUSH_PUSH), 7);
	expect("ctx: operation 2 alone (a pop with no push) stops", ctx_case(CTX_POP_ALONE), 7);
	expect("ctx: S's ATOMIC_MEM on another address stops", ctx_case(CTX_ATOMIC_ELSEWHERE), 7);
	expect("ctx: R with a count other than the list's stops", ctx_case(CTX_LIST_COUNT), 7);
	expect("ctx: the operations with no sceAgcInit (no library memory) stop", ctx_case(CTX_NO_INIT), 7);
	expect("ctx: CONTEXT_CONTROL 0 0x80018001 stops (the board froze)", ctx_case(CTX_CC_SHADOW), 7);
	expect("ctx control: CONTEXT_CONTROL 0x80000000 0x80000000 (the kernel's) passes", ctx_case(CTX_CC_PLAIN), 0);
	expect("ctx: CLEAR_STATE 5 stops", ctx_case(CTX_CLEAR_5), 7);
	expect("ctx control: CLEAR_STATE 3 (operation 0x13) passes", ctx_case(CTX_CLEAR_3), 0);
	expect("ctx: 9 pairs of operations 3 and 2 in one buffer pass (S's RELEASE_MEM is no cut)",
	       ctx_case(CTX_NINE_PAIRS), 0);
	expect("ctx control: the same with a context that is not S's (18 interrupt cuts) stops",
	       ctx_case(CTX_NINE_PAIRS_CUT), 7);
	/* the model across buffers, in the parent: operation 3 in one buffer, operation 2 in the next */
	struct cb c;
	memset(g_arena, 0, sizeof g_arena);
	cb_at(&c, g_buf, 2048);
	sceAgcDcbContextStateOp_0100(&c, 3);
	ariel_agc_submit_check(g_buf, (uint32_t)(c.cursor_up - g_buf), &packets, &flips);
	expect("ctx: a push in one buffer, then its pop in the next, passes (the model carried)",
	       ctx_case(CTX_POP_ALONE), 0);
	expect("ctx control: while pushed, operation 3 alone stops", ctx_case(CTX_PUSH_ALONE), 7);
	cb_at(&c, g_buf, 2048);
	sceAgcDcbContextStateOp_0100(&c, 2);
	ariel_agc_submit_check(g_buf, (uint32_t)(c.cursor_up - g_buf), &packets, &flips);
	expect("ctx: popped again, operation 2 alone stops", ctx_case(CTX_POP_ALONE), 7);
}

static void lot12b(void)
{
	unsigned packets = 0, flips = 0;
	build_12b(0);
	ariel_agc_submit_check(g_buf, g_dw, &packets, &flips);
	expect("lot 12b: the five new packets pass (19 + 6: one SET_UCONFIG_REG per register)", packets, 25);
	expect("lot 12b control: the same buffer in a child passes", stops_12b(0), 0);
	expect("lot 12b: a SET_CONTEXT_REG at 0x400 (outside the context space) stops", stops_12b(1), 7);
	expect("lot 12b: a COPY_DATA to a register stops (not seen)", stops_12b(2), 7);
	expect("lot 12b: a COPY_DATA from memory that is not GPU-visible stops", stops_12b(3), 7);
	expect("lot 12b: a COND_WRITE with compare function 7 stops", stops_12b(4), 7);
	expect("lot 12b: a COND_WRITE to a register stops (not seen)", stops_12b(5), 7);
	expect("lot 12b: a REWIND with VALID clear stops", stops_12b(6), 7);
	expect("lot 12b: a COND_INDIRECT_BUFFER (CbBranch) stops (buffers not followed)", stops_12b(7), 7);

	/* ARIEL_DIAG_HTILE off reaches a DB_Z_INFO written by SET_CONTEXT_REG too */
	const uint32_t z = DB_Z_INFO_TILE_SURFACE_ENABLE | 0x43u;
	build_12b(0);
	uint32_t *cx = g_buf + g_dw - 26;               /* the SET_CONTEXT_REG: the first appended packet */
	expect("diag htile (direct): the appended SET_CONTEXT_REG found", cx[0], 0xc0016900u);
	cx[1] = 0x10, cx[2] = z;
	unsetenv("ARIEL_DIAG_HTILE");
	ariel_agc_submit_check(g_buf, g_dw, &packets, &flips);
	expect("diag htile (direct), control: no key, DB_Z_INFO untouched", cx[2], z);
	setenv("ARIEL_DIAG_HTILE", "off", 1);
	ariel_agc_submit_check(g_buf, g_dw, &packets, &flips);
	expect("diag htile off (direct): TILE_SURFACE_ENABLE cleared in the packet", cx[2], 0x43u);
	unsetenv("ARIEL_DIAG_HTILE");
}

/*
 * The title's compute queues (sdk/PROPOSAL-compute-queue/proposal.md, Concretely 4 and 6). A buffer shaped
 * like title C's calibration (AcbWaitRegMem on a label, AcbCopyData of the GPU clock, four times) plus
 * the other Acb writers and an interrupt release, written with Ariel's own libSceAgc.
 */
uint32_t *sceAgcAcbWaitRegMem(struct cb *buf, uint8_t size, uint8_t compare, uint8_t policy, const volatile void *address,
			      uint64_t reference, uint64_t mask, uint32_t poll);
uint32_t *sceAgcAcbCopyData(struct cb *buf, uint8_t dst, uint8_t dcp, uint64_t daddr, uint8_t src, uint8_t scp,
			    uint64_t saddr, uint8_t item, uint8_t wc);
uint32_t *sceAgcAcbWriteData(struct cb *buf, uint8_t dst, uint8_t cp, uint64_t address, const void *data, uint32_t n,
			     uint8_t increment, uint8_t confirm);
uint32_t *sceAgcAcbAcquireMem(struct cb *buf, uint32_t gcr, const volatile void *base, uint64_t size, uint32_t poll);
uint32_t *sceAgcAcbEventWrite(struct cb *buf, uint8_t type, const volatile void *address);
uint32_t *sceAgcAcbPushMarker(struct cb *buf, const char *str, uint32_t color);
uint32_t *sceAgcAcbPopMarker(struct cb *buf);
uint32_t *sceAgcAcbSetMarker(struct cb *buf, const char *str, uint32_t color);
uint32_t *sceAgcAcbSetMarkerSpan(struct cb *buf, const char *str, uint32_t length, uint32_t color);
uint32_t *sceAgcAcbResetQueue(struct cb *buf, uint32_t op, uint32_t state);
uint32_t *sceAgcAcbJump(struct cb *buf, uint8_t cachePolicy, const uint32_t *target, uint32_t n);
uint32_t *sceAgcAcbCondExec(struct cb *buf, const volatile uint32_t *address, uint32_t n);
uint32_t *sceAgcAcbDispatchIndirect(struct cb *buf, const volatile void *args, uint32_t modifier);
uint32_t *sceAgcAcbRewind(struct cb *buf, uint32_t initialState);
uint32_t *sceAgcAcbAtomicMem(struct cb *buf, uint8_t atomicOp, uint8_t command, const volatile void *address,
			     uint32_t cachePolicy, uint64_t srcData, uint64_t compareData, uint16_t loopInterval);
uint32_t *sceAgcAcbSetFlip(struct cb *buf, uint32_t videoOutHandle, int32_t displayBufferIndex, uint32_t flipMode,
			   int64_t flipArg);
uint32_t *sceAgcAcbWaitUntilSafeForRendering(struct cb *buf, uint32_t handle, uint32_t index);
uint32_t *sceAgcAcbSetWorkloadsActive(struct cb *buf, uint32_t streamId, const uint32_t *ids, uint32_t count);
uint32_t *sceAgcAcbSetWorkloadComplete(struct cb *buf, uint32_t streamId, uint32_t workloadId);
uint32_t *sceAgcAcbSetWorkloadStreamInactive(struct cb *buf, uint32_t streamId);
uint32_t *sceAgcAcbMemSemaphore(struct cb *buf, const volatile void *address, uint8_t waitForMailbox,
				uint8_t signalType, uint8_t operation);
int sceAgcDriverSubmitAcb(uint32_t queue, const struct agc_submit_packet *packet);
int sceAgcDriverSubmitMultiAcbs(uint32_t queue, uint32_t *const *addrs, const uint32_t *sizes_dw, uint32_t count);
void ariel_agc_submit_check_queue(uint32_t queue, const uint32_t *p, uint32_t dw, unsigned *packets, unsigned *flips);

#define ACB_AT   3300u          /* the compute buffers: [3300, 3700) of the arena, 200 dwords each */
#define ACB_DATA 3800u          /* their labels and timestamps */

/* an Acb at ACB_AT + 200 * slot whose interrupt release carries `ctx`; defect: 1 a draw appended,
 * 2 a context register, 3 a flip, 4 the first wait on the PFP; its length. g_acb_copy0, when not 0,
 * is slot 0's first COPY_DATA destination */
static uint64_t g_acb_copy0;
static uint32_t build_acb(unsigned slot, uint32_t ctx, int defect)
{
	uint32_t *b = g_arena + ACB_AT + 200u * slot;
	memset(b, 0, 200 * 4);
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = b;
	c.top = c.cursor_down = b + 200;
	uint32_t *label = g_arena + ACB_DATA;
	for (unsigned k = 0; k < 4; k++) {
		uint32_t *w = sceAgcAcbWaitRegMem(&c, 0, 3, 0, label, 1, 0xffffffffu, 400);
		if (defect == 4 && k == 0)
			w[5] |= 1u << 8;                /* the wait after the tag: WAIT_REG_MEM_PFP */
		sceAgcAcbCopyData(&c, 2, 3, !slot && !k && g_acb_copy0 ? g_acb_copy0 : arena_at(ACB_DATA + 8u + 2u * k),
				  9, 3, 0, 1, 0);
	}
	static const uint32_t one = 1;
	sceAgcAcbWriteData(&c, 5, 0, arena_at(ACB_DATA + 2), &one, 1, 0, 1);
	sceAgcAcbAcquireMem(&c, 0x300, g_arena + ACB_DATA, 64, 400);
	sceAgcAcbEventWrite(&c, 7, NULL);
	sceAgcCbDispatch(&c, 1, 1, 1, 1);
	sceAgcCbReleaseMem(&c, 0x28, 0, 1, 3, g_arena + ACB_DATA + 4, 2, 0, 0, 1, 2, ctx);
	if (defect == 1)
		sceAgcDcbDrawIndex(&c, 6, g_arena + ACB_DATA + 32, 0x40000000u);
	if (defect == 2)
		sceAgcDcbSetCxRegisterDirect(&c, (struct pair){ 0x8f, 0 });
	if (defect == 3)
		sceAgcDcbSetFlip(&c, 1, 0, 3, 0);
	if (defect >= 5) {              /* class A, step 1: the Acb markers and flow writers */
		sceAgcAcbPushMarker(&c, "class A1", 0);
		sceAgcAcbResetQueue(&c, 0x3ff, 0);
		sceAgcAcbSetMarker(&c, "mark", 0);
		sceAgcAcbSetMarkerSpan(&c, "span", 4, 0);
		sceAgcAcbCondExec(&c, label, 4);
		sceAgcCbNop(&c, 4);
		sceAgcAcbDispatchIndirect(&c, defect == 6 ? (const void *)(uintptr_t)0x10000u : g_arena + ACB_DATA + 32,
					  1);
		sceAgcAcbRewind(&c, defect == 7 ? 0u : 1u);
		sceAgcAcbPopMarker(&c);
	}
	if (defect >= 8) {              /* class A, step 2: ATOMIC_MEM on the arena's last dword */
		sceAgcAcbAtomicMem(&c, defect == 9 ? 47u : 15u, defect == 10 ? 1u : 0u, g_arena + 4095, 0, 1, 0, 0);
		if (defect == 11)
			sceAgcAcbMemSemaphore(&c, g_arena + ACB_DATA + 40, 0, 0, 6);
	}
	/* class A, step 3: 12 an Acb flip, 13 an Acb rendering wait, 14 a workload stream made
	 * inactive (its tag's WRITE_DATA to a register), 15 a workload completed (the ATOMIC_MEM on the
	 * console's table), 16 a workload marker on a stream not registered (nothing written) */
	if (defect == 12)
		sceAgcAcbSetFlip(&c, 1, 0, 3, 0);
	if (defect == 13)
		sceAgcAcbWaitUntilSafeForRendering(&c, 1, 0);
	if (defect == 14)
		sceAgcAcbSetWorkloadStreamInactive(&c, 1);
	if (defect == 15)               /* its tag before the atomic: SET_UCONFIG_REG of uconfig 0x342 */
		sceAgcAcbSetWorkloadComplete(&c, 1, 5);
	if (defect == 16) {
		sceAgcAcbSetWorkloadsActive(&c, 2, (const uint32_t[]){ 0 }, 1);
		sceAgcAcbSetWorkloadComplete(&c, 2, 0);
		sceAgcAcbSetWorkloadStreamInactive(&c, 2);
	}
	return (uint32_t)(c.cursor_up - b);
}

/* a graphics buffer: one SET_BASE (compute-type when `compute`, else graphics-type), then a
 * compute program and a 3-dword DISPATCH_INDIRECT, or (`draw`) a pixel shader and a DRAW_INDIRECT;
 * the graphics walk's exit status */
static int gfx_base_walk(bool compute, bool draw)
{
	memset(g_arena, 0, sizeof g_arena);
	uint32_t *b = g_arena + 2560u, n = 0, *g = g_arena + 3072u, *args = g_arena + 2192u;  /* 256-byte aligned */
	g[0] = 0xbf810000u;                     /* s_endpgm */
	uint64_t pg = (uint64_t)(uintptr_t)g, ab = (uint64_t)(uintptr_t)args;
	args[0] = args[1] = args[2] = 1;
	b[n++] = compute ? 0xc0021102u : 0xc0021100u, b[n++] = 1, b[n++] = (uint32_t)ab, b[n++] = (uint32_t)(ab >> 32);
	b[n++] = 0xc0027600u, b[n++] = draw ? 0x8u : 0x20cu, b[n++] = (uint32_t)(pg >> 8), b[n++] = (uint32_t)(pg >> 40);
	if (draw)
		b[n++] = 0xc0032400u, b[n++] = 0, b[n++] = 0, b[n++] = 0, b[n++] = 2;  /* title F's DRAW_INDIRECT */
	else
		b[n++] = 0xc0011600u, b[n++] = 0, b[n++] = 0x41u;     /* title F's DISPATCH_INDIRECT */
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		unsigned packets, flips;
		freopen("/dev/null", "w", stdout);
		ariel_agc_submit_check_queue(0, b, n, &packets, &flips);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* walks an Acb (defect as build_acb) as a buffer of `queue` in a child; its exit status */
static int acb_walk(uint32_t queue, int defect)
{
	uint32_t dw = build_acb(0, 0x11, defect);
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		unsigned packets, flips;
		freopen("/dev/null", "w", stdout);
		ariel_agc_submit_check_queue(queue, g_arena + ACB_AT, dw, &packets, &flips);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/*
 * A child that submits, against the fake GPU: what = 0 SubmitAcb(q1, buffer 0), 1 the same through
 * SubmitMultiAcbs(q1, {buffer 0}), 2 SubmitMultiAcbs(q1, count 0); then, when q2 is not 0, buffer 1
 * on q2 and the graphics buffer (build(true, true), a flip and an interrupt). hold_ms > 0: queue q1
 * is held that long, the log taken at hold_ms / 2 into g_log's second half; -1 held for ever. Its
 * exit status; the log in g_log.
 */
static char g_mid[4096];
static const char *g_cq_out;            /* the child's stdout goes here when set (else /dev/null) */
static uint32_t g_cq_ts;                /* when not 0: g_cq_ts + k at the Acb's COPY_DATA destination k */
static int cq_child(int what, uint32_t q1, uint32_t q2, int hold_ms)
{
	build(true, true);
	uint32_t dw0 = build_acb(0, 0x11, 0), dw1 = build_acb(1, 0x22, 0);
	g_arena[ACB_DATA] = 1;          /* the four waits' label: they hold when first read (W-A) */
	for (unsigned k = 0; g_cq_ts && k < 4; k++)
		((uint64_t *)(void *)(g_arena + ACB_DATA + 8u))[k] = g_cq_ts + k;
	g_log[0] = 0;
	g_mid[0] = 0;
	memset(g_labels, 0, sizeof g_labels);
	g_wait_rc = 0;
	g_lost_mark = -1;
	for (unsigned q = 0; q < AGC_CQ_END; q++)
		g_cq_hold[q] = 0;
	if (hold_ms && q1 < AGC_CQ_END)
		g_cq_hold[q1] = 1;
	char *mid = (char *)g_cq_hold + 1024;   /* the shared page's tail */
	mid[0] = 0;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		freopen(g_cq_out ? g_cq_out : "/dev/null", "w", stdout);
		uint32_t *a0 = g_arena + ACB_AT;
		struct agc_submit_packet k0 = { a0, dw0, 0, { 0 } };
		struct agc_submit_packet k1 = { g_arena + ACB_AT + 200, dw1, 0, { 0 } };
		struct agc_submit_packet kg = { g_buf, g_dw, 0, { 0 } };
		if (what == 0)
			sceAgcDriverSubmitAcb(q1, &k0);
		else
			sceAgcDriverSubmitMultiAcbs(q1, &a0, &dw0, what == 2 ? 0 : 1);
		if (q2) {
			sceAgcDriverSubmitAcb(q2, &k1);
			sceAgcDriverSubmitDcb(&kg);
		}
		if (hold_ms > 0) {
			struct timespec ts = { 0, (long)hold_ms * 500000L };
			nanosleep(&ts, NULL);
			pthread_mutex_lock(&g_loglock);
			snprintf(mid, 3000, "%s", g_log);
			pthread_mutex_unlock(&g_loglock);
			g_cq_hold[q1] = 0;
		}
		ariel_agc_submit_drain();
		fflush(stdout);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	snprintf(g_mid, sizeof g_mid, "%s", mid);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void check_log(const char *what, bool ok, const char *log)
{
	g_checks++;
	if (ok) {
		printf("[agcsubmit] %s\n", what);
		return;
	}
	printf("[bad] %s: \"%s\"\n", what, log);
	g_bad++;
}

/* one buffer on queue 0x21 with `written + k` at its four COPY_DATA destinations, the child's output
 * read back: how many of the four lines "wrote <destination> (8 bytes): <expected + k>" it printed;
 * every COPY_DATA line counted in g_copy_lines */
static unsigned g_copy_lines;
static char g_copy_text[8192];          /* the last cq_copies child's output */
static unsigned cq_copies(uint32_t written, uint32_t expected)
{
	char out[] = "/tmp/test_agc_submit_cq_XXXXXX";
	int fd = mkstemp(out);
	if (fd < 0)
		return 99;
	close(fd);
	g_cq_ts = written;
	g_cq_out = out;
	int st = cq_child(0, 0x21, 0, 0);
	g_cq_out = NULL;
	g_cq_ts = 0;
	char *text = g_copy_text;
	FILE *f = fopen(out, "r");
	size_t got = f ? fread(text, 1, sizeof g_copy_text - 1, f) : 0;
	text[got] = 0;
	if (f)
		fclose(f);
	unlink(out);
	if (st)
		return 98;
	unsigned seen = 0;
	for (unsigned k = 0; k < 4; k++) {
		char line[160];
		snprintf(line, sizeof line, "wrote %#" PRIx64 " (8 bytes): %#x\n", arena_at(ACB_DATA + 8u + 2u * k),
			 expected + k);
		seen += strstr(text, line) != NULL;
	}
	g_copy_lines = 0;
	for (const char *s = text; (s = strstr(s, "COPY_DATA at dword")); s++)
		g_copy_lines++;
	return seen;
}

static void parts_log(char *out, size_t size, uint32_t q, uint32_t at, uint32_t dw, const char *mark, const char *event);

static void compute_queues(void)
{
	unsigned packets = 0, flips = 0;
	uint32_t dw = build_acb(0, 0x11, 0);
	ariel_agc_submit_check_queue(0x20, g_arena + ACB_AT, dw, &packets, &flips);
	expect("compute: title C's calibration and the other Acb writers pass the compute walk (21 packets: each wait between two thread-trace tags)",
	       packets, 21);
	expect("compute control: the same buffer in a child passes", acb_walk(0x20, 0), 0);
	expect("compute: a draw in an Acb stops", acb_walk(0x20, 1), 7);
	expect("compute control: the same draw passes the walk with the compute flag off (queue 0)", acb_walk(0, 1), 0);
	expect("compute: a context register in an Acb stops", acb_walk(0x20, 2), 7);
	expect("compute: a flip in an Acb stops", acb_walk(0x20, 3), 7);
	expect("compute: a WAIT_REG_MEM on the PFP in an Acb stops", acb_walk(0x20, 4), 7);
	expect("compute: the class A1 Acb packets (markers, reset, COND_EXEC, DISPATCH_INDIRECT, REWIND) pass",
	       acb_walk(0x20, 5), 0);
	expect("compute: an Acb DISPATCH_INDIRECT whose arguments are not GPU-visible stops", acb_walk(0x20, 6), 7);
	expect("compute: an AcbRewind with VALID clear stops", acb_walk(0x20, 7), 7);
	expect("compute control: the graphics walk refuses the Acb DISPATCH_INDIRECT (no SET_BASE)", acb_walk(0, 5), 7);
	/* the gfx ring's DISPATCH_INDIRECT reads the compute-type base (board run
	 * 20261218-165803-compute-setbase), the indirect draws the graphics-type one (implied); control
	 * m43 (one base) lets both stops through */
	expect("compute: a graphics DISPATCH_INDIRECT after only a graphics-type SET_BASE stops", gfx_base_walk(false, false), 7);
	expect("compute control: the same after a compute-type SET_BASE passes", gfx_base_walk(true, false), 0);
	expect("compute: a DRAW_INDIRECT after only a compute-type SET_BASE stops", gfx_base_walk(true, true), 7);
	expect("compute control: the same after a graphics-type SET_BASE passes", gfx_base_walk(false, true), 0);
	expect("compute: a 32-bit ATOMIC_MEM (ADD_RTN_32) on the arena's last dword passes", acb_walk(0x20, 8), 0);
	expect("compute: a 64-bit ATOMIC_MEM (ADD_RTN_64) there stops (8 bytes, 4 past the arena)",
	       acb_walk(0x20, 9), 7);
	expect("compute: an ATOMIC_MEM that loops until its compare is met stops", acb_walk(0x20, 10), 7);
	expect("compute: a MEM_SEMAPHORE stops (who signals it is not known)", acb_walk(0x20, 11), 7);
	g_log[0] = 0;
	expect("compute: an AcbSetFlip stops (the queue's worker carries out no flip)", acb_walk(0x20, 12), 7);
	check_log("compute: the stop names sceAgcAcbSetFlip", strstr(g_log, "sceAgcAcbSetFlip") != NULL, g_log);
	g_log[0] = 0;
	expect("compute: an AcbWaitUntilSafeForRendering stops (no gate on the queue)", acb_walk(0x20, 13), 7);
	check_log("compute: the stop names the compute rendering wait",
		  strstr(g_log, "sceAgcAcbWaitUntilSafeForRendering") != NULL, g_log);
	g_log[0] = 0;
	expect("compute: a workload stream made inactive stops at its tag's register write", acb_walk(0x20, 14), 7);
	check_log("compute: the stop names SQ_THREAD_TRACE_USERDATA_3",
		  strstr(g_log, "SQ_THREAD_TRACE_USERDATA_3") != NULL, g_log);
	g_log[0] = 0;
	expect("compute: a workload completed stops at the ATOMIC_MEM on the console's table", acb_walk(0x20, 15), 7);
	check_log("compute: the stop names the workload table", strstr(g_log, "workload table") != NULL, g_log);
	expect("compute control: workload markers on a stream not registered write nothing, the buffer passes",
	       acb_walk(0x20, 16), 0);

	/* the queue range: 0x1f and 0x59 stop, 0x58 is carried out; MultiAcbs stops at 0x58, count 0
	 * answers before the queue is looked at */
	expect("compute: SubmitAcb on queue 0x1f stops", cq_child(0, 0x1f, 0, 0), 7);
	check_log("compute: the stop names the queue", strstr(g_log, "queue 0x1f outside") != NULL, g_log);
	expect("compute: SubmitAcb on queue 0x59 stops", cq_child(0, 0x59, 0, 0), 7);
	expect("compute: SubmitAcb on queue 0x58 is carried out", cq_child(0, 0x58, 0, 0), 0);
	char want[1024];
	build_acb(0, 0x11, 0);
	parts_log(want, sizeof want, 0x58, ACB_AT, dw, " M0", "I88,0x11 ");
	check_log("compute: queue 0x58: a submission of the preamble and each part between the four waits carried on the "
		  "CPU (W-A), the last with mark 0 (its cut's slot in its part); the event of queue 0x58 with context 0x11; "
		  "the fence",
		  !strcmp(g_log, want), g_log);
	expect("compute: SubmitMultiAcbs on queue 0x58 stops (AnyPS5's end 0x58)", cq_child(1, 0x58, 0, 0), 7);
	expect("compute: SubmitMultiAcbs on queue 0x57 is carried out", cq_child(1, 0x57, 0, 0), 0);
	check_log("compute: the multi submission's buffer on queue 0x57", strstr(g_log, "S87: P") &&
		  strstr(g_log, "I87,0x11 W87"), g_log);
	expect("compute: SubmitMultiAcbs with count 0 answers 0, even on queue 0x1f", cq_child(2, 0x1f, 0, 0), 0);
	check_log("compute: count 0 submits nothing", g_log[0] == 0, g_log);

	/* isolation (2A): queue 0x20 held 400 ms; meanwhile queue 0x21's buffer and the graphics buffer
	 * finish; then 0x20's. Control (what one worker for every queue, 2B, would do): the second buffer
	 * on the same queue 0x20 is held with it. */
	expect("compute: 0x20 held, 0x21 and graphics submitted", cq_child(0, 0x20, 0x21, 400), 0);
	check_log("compute: while queue 0x20 is held, queue 0x21's buffer is done and its event raised",
		  strstr(g_mid, "I33,0x22") && strstr(g_mid, "W33 "), g_mid);
	check_log("compute: while queue 0x20 is held, the graphics buffer flips and its fence signals",
		  strstr(g_mid, "F1,0,3") && strstr(g_mid, "W42 "), g_mid);
	check_log("compute: while queue 0x20 is held, its own event is not raised", !strstr(g_mid, "I32,"), g_mid);
	check_log("compute: once released, queue 0x20's buffer is done", strstr(g_log, "I32,0x11") && strstr(g_log, "W32 "), g_log);
	expect("compute control: 0x20 held, the second buffer on 0x20 too", cq_child(0, 0x20, 0x20, 400), 0);
	check_log("compute control: the second buffer on the held queue waits behind the first",
		  !strstr(g_mid, "0x22") && !strstr(g_mid, "W32"), g_mid);
	const char *a = strstr(g_log, "I32,0x11"), *b = strstr(g_log, "I32,0x22");
	check_log("compute control: then both, in the order submitted", a && b && a < b, g_log);

	/* 3A: a queue held for ever stops the run after 2 s, naming the queue and its waits */
	expect("compute: a buffer that never finishes stops", cq_child(0, 0x20, 0, -1), 7);
	check_log("compute: the stop names queue 0x20 and its buffer", strstr(g_log, "STOP sceAgcDriverSubmitAcb: queue "
		  "0x20, buffer #1") != NULL, g_log);

	/* Concretely 5: once a compute buffer of the first four is done, the value at each COPY_DATA
	 * destination is printed (C's four GPU clock copies, 8 bytes each). Control: the same run with
	 * other values at the destinations is seen not to match (the line is read from memory). */
	expect("compute copies: the four GPU clock destinations and their values printed", cq_copies(0x1000u, 0x1000u), 4);
	expect("compute copies: four lines, no more", g_copy_lines, 4);
	expect("compute copies control: other values in memory, the expected lines are not found",
	       cq_copies(0x2000u, 0x1000u), 0);

	/* a report line of a label that is not readable carries the whole text (agc_submit.c now_of,
	 * AGC_NOW_EIO: 62 bytes). The first COPY_DATA's destination at 0x1000, in no mapping (as
	 * tess_jump_tests: below vm.mmap_min_addr; mincore's ENOMEM shows [0x1000, 0x2000) not wholly
	 * mapped, linux v6.18 mm/mincore.c:240-242), which the walk takes as GPU-visible (g_gone_lo/hi);
	 * its line ends with the whole EIO text. Control: the other three destinations still print their
	 * values. test_agc_submit_m32 (AGC_NOW_MUTATION 1) cuts the text to the 32-byte buffers it had:
	 * the "now unreadable:" check fails (1) */
	{
		unsigned char vec[1];
		const bool unmapped = mincore((void *)(uintptr_t)0x1000u, 4096, vec) == -1 && errno == ENOMEM;
		g_acb_copy0 = 0x1000u;
		g_gone_lo = 0x1000u, g_gone_hi = 0x2000u;
		unsigned seen = cq_copies(0x1000u, 0x1000u);
		g_acb_copy0 = 0;
		g_gone_lo = g_gone_hi = 0;
		check_log("now unreadable: a COPY_DATA destination in no mapping reads \"wrote 0x1000 (8 bytes): not "
			  "readable: EIO, no mapping or the mapping could not be read\", the whole text",
			  unmapped && seen == 3 && strstr(g_copy_text, " wrote 0x1000 (8 bytes): not readable: EIO, no "
							  "mapping or the mapping could not be read\n"), g_copy_text);
		check_log("now unreadable control: the three other COPY_DATA destinations print their values",
			  seen == 3 && g_copy_lines == 4, g_copy_text);
	}

	/* the board without a compute backend (NULL ops): a compute buffer stops by name */
	g_nocq = true;
	expect("compute: with no compute backend SubmitAcb stops", cq_child(0, 0x20, 0, 0), 7);
	g_nocq = false;
	check_log("compute: the stop says the backend is not written", strstr(g_log, "GPU side is not written yet") != NULL,
		  g_log);
}

/*
 * The compute-queue probe's buffers (system/cq_probe.c, cq_probe_cb.h; sdk/PROPOSAL-compute-queue/amendment-1.md
 * amendment 1, F3 A), the same words the board run hands over, walked here as a graphics buffer and
 * as a compute buffer of queue 0x20: each must pass the walk (a stop here would stop the probe on
 * the board), the dispatch in the console's words, the argument block where each shader's table
 * reads it, and part 2's four COPY_DATAs of the GPU clock at four addresses, as the walk records
 * them. Control: the copies into one address are four copies at one address. The shaders'
 * interfaces are tests/compute/fill.json (addr64 + u32) and fill_cl's HSA
 * table (blob_test.c: s[0:3] the private segment buffer, s[4:5] the kernarg address).
 */
#include "cq_probe_cb.h"

static void cq_probe_buffers(void)
{
	memset(g_arena, 0, sizeof g_arena);
	unsigned a = (unsigned)((256u - (uintptr_t)g_arena % 256u) % 256u / 4u);   /* the code 256-byte aligned */
	struct ariel_cs cs[2];
	memset(cs, 0, sizeof cs);
	for (unsigned s = 0; s < 2; s++) {
		cs[s].va = arena_at(a + 64u * s);
		cs[s].rsrc1 = 0x002c0040u + s, cs[s].rsrc2 = 0x8cu, cs[s].rsrc3 = 0;
		cs[s].resource_limits = 0x01000000u, cs[s].cu_mask = 0xffffffffu, cs[s].num_se = 2;
		cs[s].block[0] = 64, cs[s].block[1] = 1, cs[s].block[2] = 1;
		cs[s].abi.num_user = 2, cs[s].abi.arg_bytes = 12, cs[s].abi.arg_align = 8;
	}
	cs[0].user_sgprs = 3;
	cs[0].abi.user[0] = (struct ariel_cs_user){ ARIEL_CS_USER_ADDR64, 0, 0 };
	cs[0].abi.user[1] = (struct ariel_cs_user){ ARIEL_CS_USER_U32, 2, 8 };
	cs[1].user_sgprs = 6;
	cs[1].abi.user[0] = (struct ariel_cs_user){ ARIEL_CS_USER_PRIVATE_SEGMENT_BUFFER, 0, 0 };
	cs[1].abi.user[1] = (struct ariel_cs_user){ ARIEL_CS_USER_KERNARG_PTR, 4, 0 };
	uint8_t *karg = (uint8_t *)(void *)(g_arena + 256);
	uint32_t *gb = g_arena + 1024, *cb2 = g_arena + 2048;
	uint64_t dst = arena_at(640);
	unsigned packets = 0, flips = 0;
	for (unsigned s = 0; s < 2; s++)
		for (unsigned q = 0; q < 2; q++) {
			struct cb c;
			memset(&c, 0, sizeof c);
			c.bottom = c.cursor_up = q ? cb2 : gb;
			c.top = c.cursor_down = c.bottom + 1024;
			expect("cq probe: the argument block fits the table", cqp_dispatch(&c, &cs[s], dst, 0x5EED1234u, 16384,
										  karg + 64u * s), 1);
			uint32_t dw = (uint32_t)(c.cursor_up - c.bottom);
			ariel_agc_submit_check_queue(q ? 0x20u : 0u, c.bottom, dw, &packets, &flips);
			expect("cq probe: a dispatch is 6 SET_SH_REG and a DISPATCH_DIRECT", packets, 7);
			/* (6 + 2) + (2 + 2) * 2 + (6 + 2) + (1 + 2) + (n + 2) + 5, n user SGPRs */
			expect("cq probe: SET_SH_REG + DISPATCH_DIRECT dwords", dw, s ? 40 : 37);
			const uint32_t *d = c.cursor_up - 5;
			expect("cq probe: DISPATCH_DIRECT in the console's header, 16384 x 1 x 1, initiator 0x41",
			       d[0] == 0xc0031500u && d[1] == 16384 && d[2] == 1 && d[3] == 1 && d[4] == 0x41u, 1);
			const uint32_t *u = d - (s ? 6 : 3);
			if (!s)
				expect("cq probe: fill's user data = dst, value (fill.json)",
				       u[-2] == 0xc0037600u + 0 && u[-1] == 0x240u && u[0] == (uint32_t)dst &&
				       u[1] == (uint32_t)(dst >> 32) && u[2] == 0x5EED1234u, 1);
			else
				expect("cq probe: fill_cl's user data = 0 x 4, the kernarg address; the block holds dst, value",
				       u[-1] == 0x240u && !u[0] && !u[1] && !u[2] && !u[3] &&
				       u[4] == (uint32_t)(uintptr_t)(karg + 64) && u[5] == (uint32_t)((uintptr_t)(karg + 64) >> 32) &&
				       !memcmp(karg + 64, &dst, 8) && *(uint32_t *)(void *)(karg + 72) == 0x5EED1234u, 1);
		}
	volatile uint32_t *lab = g_arena + 384;
	volatile uint64_t *gts = (volatile uint64_t *)(void *)(g_arena + 448);
	volatile uint64_t *cts = (volatile uint64_t *)(void *)(g_arena + 512);
	struct agc_copy cp[AGC_MAX_COPIES];
	for (int control = 0; control < 2; control++) {
		struct cb g, c;
		memset(&g, 0, sizeof g);
		memset(&c, 0, sizeof c);
		g.bottom = g.cursor_up = gb, g.top = g.cursor_down = gb + 1024;
		c.bottom = c.cursor_up = cb2, c.top = c.cursor_down = cb2 + 1024;
		expect("cq probe: part 2's buffers written",
		       cqp_waits(&g, &c, &cs[0], dst, 16384, karg + 128, lab, gts, cts, control), 1);
		uint32_t gdw = (uint32_t)(g.cursor_up - g.bottom), cdw = (uint32_t)(c.cursor_up - c.bottom);
		ariel_agc_submit_check_queue(0, gb, gdw, &packets, &flips);
		expect("cq probe: part 2's graphics buffer, 4 x (7 + 2 RELEASE_MEM) packets", packets, 36);
		ariel_agc_submit_check_queue(0x20, cb2, cdw, &packets, &flips);
		printf("[agcsubmit] cq probe: part 2%s: graphics %u dwords, compute %u dwords, %u packets\n",
		       control ? " (control)" : "", gdw, cdw, packets);
		/* each wait between its two SQ_THREAD_TRACE_USERDATA tags (agc_cb.c record_wait), then the copy */
		expect("cq probe: part 2's compute buffer, 4 x (3 + 1) packets", packets, 16);
		expect("cq probe: the compute buffer's 4 copies", ariel_agc_submit_check_copies(0x20, cb2, cdw, cp), 4);
		unsigned good = 0;
		for (unsigned k = 0; k < 4; k++)
			good += cp[k].va == (uint64_t)(uintptr_t)&cts[8 * (control ? 0 : k)] && cp[k].bytes == 8;
		expect(control ? "cq probe control: the four copies at one address"
			       : "cq probe: the four copies at four addresses, 8 bytes", good, 4);
	}
}

/* ---- sceAgcDcbJump followed by the submission (sdk/PROPOSAL-dcb-jump.md 1B, 2A, 3A) */

uint32_t *sceAgcDcbJump(struct cb *buf, uint8_t mode, uint8_t cp, const uint32_t *target, uint32_t n);

#define JP 3600u        /* the buffer handed over */
#define JT 3730u        /* target T */
#define JU 3860u        /* target U */
static uint32_t *g_jflip;

static void cb_at(struct cb *c, uint32_t *at, uint32_t n)
{
	memset(c, 0, sizeof *c);
	c->bottom = c->cursor_up = at;
	c->top = c->cursor_down = at + n;
}

/*
 * Case `which` submitted in a child against the fake GPU (11: checked as a compute buffer); the
 * log in g_log, the exit status returned. T: 4 NOPs, a flip, 4 NOPs; U: 4 NOPs; the parent P:
 * 4 NOPs, then the case's jump, then what follows it.
 */
static int jump_child(int which)
{
	memset(g_arena + JP, 0, (4096u - JP) * 4u);
	uint32_t *P = g_arena + JP, *T = g_arena + JT, *U = g_arena + JU;
	struct cb p, t, u;
	cb_at(&p, P, 128), cb_at(&t, T, 128), cb_at(&u, U, 128);
	sceAgcCbNop(&t, 4);
	g_jflip = sceAgcDcbSetFlip(&t, 1, 0, 3, 0);
	sceAgcCbNop(&t, 4);
	sceAgcCbNop(&u, 4);
	sceAgcCbNop(&p, 4);
	uint32_t tdw = (uint32_t)(t.cursor_up - T), udw = (uint32_t)(u.cursor_up - U);
	uint32_t *j;
	switch (which) {
	case 0:         /* title C's shape: a chain at the end; a type-2 word after it the CP never reads */
	case 2:         /* control: the same jump unchained, so the word after it is read */
		sceAgcDcbJump(&p, which == 0, 0, T, tdw);
		*p.cursor_up++ = 0x80000000u;
		break;
	case 1:         /* a call: U, then the parent's 4 NOPs after the packet */
		sceAgcDcbJump(&p, 0, 0, U, udw);
		sceAgcCbNop(&p, 4);
		break;
	case 3:         /* nested: a call to T, which chains to U; then the parent's NOPs */
		cb_at(&t, T, 128);
		sceAgcCbNop(&t, 4);
		sceAgcDcbJump(&t, 1, 0, U, udw);
		sceAgcDcbJump(&p, 0, 0, T, (uint32_t)(t.cursor_up - T));
		sceAgcCbNop(&p, 4);
		break;
	case 4:         /* a target of 0 dwords */
		sceAgcDcbJump(&p, 1, 0, T, 0);
		break;
	case 5:         /* a target outside GPU-visible memory */
		sceAgcDcbJump(&p, 1, 0, (const uint32_t *)(uintptr_t)0x10000u, 4);
		break;
	case 6:         /* a predicated jump */
		j = sceAgcDcbJump(&p, 1, 0, T, tdw);
		j[0] |= 1u;
		break;
	case 7:         /* a chain to itself */
		sceAgcDcbJump(&p, 1, 0, P + 4, 4);       /* the packet itself: no run between */
		break;
	case 8:         /* a call to itself */
		sceAgcDcbJump(&p, 0, 0, P, 8);
		break;
	case 9:         /* a call inside a COND_EXEC's range (mesa ac_emit_cp_cond_exec's words) */
		*p.cursor_up++ = 0xc0032200u;
		*p.cursor_up++ = (uint32_t)(uintptr_t)(g_arena + 4000);
		*p.cursor_up++ = (uint32_t)((uint64_t)(uintptr_t)(g_arena + 4000) >> 32);
		*p.cursor_up++ = 0;
		*p.cursor_up++ = 4;
		sceAgcDcbJump(&p, 0, 0, U, udw);
		break;
	case 10:        /* a type-2 word inside the target */
		U[udw] = 0x80000000u;
		sceAgcDcbJump(&p, 1, 0, U, udw + 1);
		break;
	case 11:        /* a compute buffer: sceAgcAcbJump (always a chain); a type-2 word after it */
		sceAgcAcbJump(&p, 0, U, udw);
		*p.cursor_up++ = 0x80000000u;
		break;
	case 12:        /* a compute buffer: the same jump to memory that is not GPU-visible */
		sceAgcAcbJump(&p, 0, (const uint32_t *)(uintptr_t)0x10000u, 4);
		break;
	case 13:        /* control: a compute buffer, the Dcb form unchained, so the word after it is read */
		sceAgcDcbJump(&p, 0, 0, U, udw);
		*p.cursor_up++ = 0x80000000u;
		break;
	}
	uint32_t pdw = (uint32_t)(p.cursor_up - P);
	g_log[0] = 0;
	memset(g_labels, 0, sizeof g_labels);
	g_wait_rc = 0;
	g_lost_mark = -1;
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		freopen("/dev/null", "w", stdout);
		if (which >= 11) {      /* checked as a compute buffer; 9 if not the parent's NOP, the jump
					 * and the target's NOP */
			unsigned packets, flips;
			ariel_agc_submit_check_queue(0x20, P, pdw, &packets, &flips);
			_exit(packets == 3u ? 0 : 9);
		}
		struct agc_submit_packet pk = { P, pdw, 0, { 0 } };
		sceAgcDriverSubmitDcb(&pk);
		ariel_agc_submit_drain();
		_exit(0);
	}
	int st = 0;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/*
 * What a pending buffer would write (the stop's report, agc_submit.c note_write): each memory-writing
 * packet the walk sees, a location written twice kept once with its last write, a timestamp only
 * counted, and at most AGC_MAX_WRITES locations. Control: AGC_WRITES_MUTATION=1 (test_agc_submit_m1)
 * keeps the first write, so the repeated location's value and dword are wrong ("[bad] writes:").
 */
#define PK(op, n) (0xc0000000u | (uint32_t)((n) - 2u) << 16 | (uint32_t)(op) << 8)
static unsigned wr_lo(volatile uint32_t *a) { return (uint32_t)(uintptr_t)a; }
static unsigned wr_hi(volatile uint32_t *a) { return (uint32_t)((uintptr_t)a >> 32); }

static void pending_writes(void)
{
	uint32_t *b = g_arena + 3700;
	volatile uint32_t *t = g_arena + 3900;
	unsigned n = 0, at_second = 0;
	/* WRITE_DATA twice to t[0]: memory (dst_sel 5), then TC_L2 (dst_sel 2) with write confirm [20],
	 * title F's form (amendment 3) */
	for (int k = 0; k < 2; k++) {
		if (k)
			at_second = n;
		b[n++] = PK(0x37, 5), b[n++] = k ? 2u << 8 | 1u << 20 : 5u << 8, b[n++] = wr_lo(&t[0]), b[n++] = wr_hi(&t[0]);
		b[n++] = k ? 0x22u : 0x11u;
	}
	/* RELEASE_MEM data selector 1 (32 bits), 2 (64 bits), 3 (the timestamp): dword 2 [31:29] */
	/* the first with event 0x14 index 5, GCR SEQ | GL2_WB | GLM_INV | GLM_WB and bit 16 (no name
	 * here), cache policy 3, dst_sel 1 (TC_L2): its cache path decoded (agc_submit.c
	 * ariel_agc_write_path) */
	b[n++] = PK(0x49, 8), b[n++] = 0x14u | 5u << 8 | 1u << 12 | 1u << 13 | 1u << 16 | 1u << 21 | 1u << 22 | 3u << 25;
	b[n++] = 1u << 29 | 1u << 16, b[n++] = wr_lo(&t[2]), b[n++] = wr_hi(&t[2]);
	b[n++] = 0x6058u, b[n++] = 0, b[n++] = 0;
	b[n++] = PK(0x49, 8), b[n++] = 0, b[n++] = 2u << 29, b[n++] = wr_lo(&t[4]), b[n++] = wr_hi(&t[4]);
	b[n++] = 2u, b[n++] = 1u, b[n++] = 0;
	b[n++] = PK(0x49, 8), b[n++] = 0, b[n++] = 3u << 29, b[n++] = wr_lo(&t[6]), b[n++] = wr_hi(&t[6]);
	b[n++] = 0, b[n++] = 0, b[n++] = 0;
	/* COPY_DATA immediate (src_sel 5) to memory (dst_sel 5), 4 bytes */
	b[n++] = PK(0x40, 6), b[n++] = 5u | 5u << 8, b[n++] = 0x77u, b[n++] = 0, b[n++] = wr_lo(&t[8]), b[n++] = wr_hi(&t[8]);
	/* COND_WRITE: function 3, poll memory [4], write memory [9:8] = 1; dword 8 the value */
	b[n++] = PK(0x45, 9), b[n++] = 3u | 0x10u | 1u << 8, b[n++] = wr_lo(&t[0]), b[n++] = wr_hi(&t[0]);
	b[n++] = 1u, b[n++] = ~0u, b[n++] = wr_lo(&t[10]), b[n++] = wr_hi(&t[10]), b[n++] = 0x99u;
	/* ATOMIC_MEM (the compute form), operation 7, single pass, source 1 */
	b[n++] = PK(0x1e, 9), b[n++] = 7u, b[n++] = wr_lo(&t[12]), b[n++] = wr_hi(&t[12]);
	b[n++] = 1u, b[n++] = 0, b[n++] = 0, b[n++] = 0, b[n++] = 0;
	struct agc_write w[AGC_MAX_WRITES];
	unsigned stamps = 0;
	memset(w, 0, sizeof w);
	expect("writes: six locations", ariel_agc_submit_check_writes(0x20, b, n, w, &stamps), 6);
	expect("writes: one timestamp, not kept as a location", stamps, 1);
	expect("writes: the repeated location's last value", (long long)w[0].value, 0x22);
	expect("writes: the repeated location's last dword", w[0].at, at_second);
	expect("writes: the repeated location counted twice", w[0].count, 2);
	expect("writes: WRITE_DATA, 4 bytes", w[0].kind == AGC_W_WRITE_DATA && w[0].bytes == 4 && w[0].value_known, 1);
	char path[200];
	ariel_agc_write_path(&w[0], path, sizeof path);
	check_log("writes: the repeated location's last cache path (WRITE_DATA dword 1)",
		  !strcmp(path, "dst_sel 2 TC_L2, engine 0 ME, cache policy 0 LRU, write confirm"), path);
	ariel_agc_write_path(&w[1], path, sizeof path);
	check_log("writes: a RELEASE_MEM's cache path (dwords 1 and 2: GCR named, an unnamed bit raw)",
		  !strcmp(path, "event 0x14 index 5, GCR 0x613 GLM_WB GLM_INV GL2_WB SEQ other 0x10, cache policy 3 BYPASS, "
			  "dst_sel 1 TC_L2, int_sel 0"), path);
	ariel_agc_write_path(&w[3], path, sizeof path);
	check_log("writes: no cache path for a COPY_DATA", !path[0], path);
	expect("writes: RELEASE_MEM 32 bits", w[1].kind == AGC_W_RELEASE_MEM && w[1].bytes == 4 && w[1].value == 0x6058u &&
	       w[1].va == (uint64_t)(uintptr_t)&t[2], 1);
	expect("writes: RELEASE_MEM 64 bits", w[2].bytes == 8 && w[2].value == 0x100000002ull, 1);
	expect("writes: COPY_DATA immediate", w[3].kind == AGC_W_COPY_DATA && w[3].value_known && w[3].value == 0x77u, 1);
	expect("writes: COND_WRITE's value", w[4].kind == AGC_W_COND_WRITE && w[4].value == 0x99u &&
	       w[4].va == (uint64_t)(uintptr_t)&t[10], 1);
	expect("writes: ATOMIC_MEM's operation and source", w[5].kind == AGC_W_ATOMIC_MEM && w[5].op == 7 && w[5].value == 1,
	       1);
	/* 30 locations: AGC_MAX_WRITES kept */
	n = 0;
	for (unsigned k = 0; k < 30; k++) {
		b[n++] = PK(0x37, 5), b[n++] = 5u << 8, b[n++] = wr_lo(&t[2 * k]), b[n++] = wr_hi(&t[2 * k]);
		b[n++] = k;
	}
	expect("writes: 30 locations, AGC_MAX_WRITES kept", ariel_agc_submit_check_writes(0, b, n, w, &stamps),
	       AGC_MAX_WRITES);
	expect("writes: the last kept is the 24th location", w[AGC_MAX_WRITES - 1].va ==
	       (uint64_t)(uintptr_t)&t[2 * (AGC_MAX_WRITES - 1)], 1);
}

static void jumps(void)
{
	char want[256];
	int rc = jump_child(0);
	unsigned fl = (unsigned)(g_jflip - g_arena), fn = ((g_jflip[0] >> 16) & 0x3fffu) + 2u;
	snprintf(want, sizeof want, "P R%u+4 R%u+4 M0 R%u+4 | F1,0,3 W42 E0 ", JP, JT, fl + fn);
	check_log("jump: a chain ends the buffer at the packet; the target's runs follow, its flip cut there",
		  rc == 0 && !strcmp(g_log, want), g_log);
	rc = jump_child(2);
	check_log("jump control: unchained, the word after the packet is read and stops the run",
		  rc == 7 && strstr(g_log, "not a type-3 PM4 packet (dword 8,") != NULL, g_log);
	rc = jump_child(1);
	snprintf(want, sizeof want, "P R%u+4 R%u+4 R%u+4 | W42 E0 ", JP, JU, JP + 8);
	check_log("jump: a call runs the target, then the parent past the packet", rc == 0 && !strcmp(g_log, want),
		  g_log);
	rc = jump_child(3);
	snprintf(want, sizeof want, "P R%u+4 R%u+4 R%u+4 R%u+4 | W42 E0 ", JP, JT, JU, JP + 8);
	check_log("jump: a chain inside a called buffer returns to the caller", rc == 0 && !strcmp(g_log, want),
		  g_log);
	static const struct { int which; const char *what, *says; } stop[] = {
		{ 4, "a target of 0 dwords stops", "a jump of 0 dwords" },
		{ 5, "a target that is not GPU-visible stops", "the jump's target: [0x10000," },
		{ 6, "a predicated jump stops", "a predicated jump" },
		{ 7, "a chain to itself stops at the budget", "more than 2^20 dwords followed" },
		{ 8, "a call to itself stops at the depth", "more than 8 nested calls" },
		{ 9, "a jump inside a COND_EXEC's range stops", "inside a COND_EXEC's range" },
		{ 10, "a defect in the target names the target", "of the jump target 0x" },
		{ 12, "an Acb jump to memory that is not GPU-visible stops", "the jump's target: [0x10000," },
		{ 13, "control: an unchained jump in a compute buffer reads the word after it",
		  "not a type-3 PM4 packet (dword 8," },
	};
	rc = jump_child(11);
	check_log("jump: sceAgcAcbJump in a compute buffer is followed (the parent's NOP, the jump, the target's NOP)",
		  rc == 0, g_log);
	for (unsigned k = 0; k < sizeof stop / sizeof stop[0]; k++) {
		char what[128];
		snprintf(what, sizeof what, "jump: %s", stop[k].what);
		rc = jump_child(stop[k].which);
		check_log(what, rc == 7 && strstr(g_log, stop[k].says) != NULL, g_log);
	}
}

/*
 * sdk/PROPOSAL-flat-slot.md: a draw's v_interp_mov P10 / P20 of a FLAT_SHADE input is rewritten
 * to P0 in the program, once, before the buffer goes on. The buffer: SPI_PS_INPUT_CNTL_0..3 (n
 * values), SPI_SHADER_PGM_LO_PS / HI at the program, DRAW_INDEX_AUTO.
 */
#define FS_BUF  2560u
static uint32_t fs_buffer(uint64_t prog, const uint32_t *cntl, unsigned ncntl)
{
	uint32_t *b = g_arena + FS_BUF, n = 0;
	if (ncntl) {
		b[n++] = 0xc0006900u | ncntl << 16, b[n++] = 0x191u;        /* SET_CONTEXT_REG at 0x191 */
		for (unsigned k = 0; k < ncntl; k++)
			b[n++] = cntl[k];
	}
	b[n++] = 0xc0027600u, b[n++] = 0x8u, b[n++] = (uint32_t)(prog >> 8), b[n++] = (uint32_t)(prog >> 40);
	b[n++] = 0xc0012d00u, b[n++] = 3, b[n++] = 2;                       /* DRAW_INDEX_AUTO, 3 vertices */
	return n;
}

/* the same buffer with SPI_SHADER_PGM_LO_PS / HI set by LOAD_SH_REG_INDEX (5 dwords, OFFSET_AND_DATA,
 * 2 pairs) of an array at FS_ARRAY */
#define FS_ARRAY  (FS_BUF + 64u)
static uint32_t fs_buffer_load(uint64_t prog, const uint32_t *cntl, unsigned ncntl)
{
	uint32_t *b = g_arena + FS_BUF, n = 0, *a = g_arena + FS_ARRAY;
	uint64_t ava = (uint64_t)(uintptr_t)a;
	a[0] = 0x8u, a[1] = (uint32_t)(prog >> 8), a[2] = 0x9u, a[3] = (uint32_t)(prog >> 40);
	b[n++] = 0xc0006900u | ncntl << 16, b[n++] = 0x191u;
	for (unsigned k = 0; k < ncntl; k++)
		b[n++] = cntl[k];
	b[n++] = 0xc0036300u, b[n++] = (uint32_t)ava, b[n++] = (uint32_t)(ava >> 32), b[n++] = 0x80000000u, b[n++] = 2;
	b[n++] = 0xc0012d00u, b[n++] = 3, b[n++] = 2;
	return n;
}

/* the 3A stop's record: the buffer walked in a child whose stdout goes to a file, read back into
 * `out`; the child's pid in *pid (the program file's name). Its exit status. */
static int fs_child_out(uint32_t n, char *out, size_t size, pid_t *pid)
{
	char path[] = "/tmp/test_agc_submit_fs3a_XXXXXX";
	int fd = mkstemp(path);
	out[0] = 0;
	if (fd < 0)
		return -1;
	g_log[0] = 0;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		dup2(fd, 1);
		unsigned packets, flips;
		ariel_agc_submit_check(g_arena + FS_BUF, n, &packets, &flips);
		fflush(stdout);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	ssize_t got = pread(fd, out, size - 1, 0);
	out[got > 0 ? got : 0] = 0;
	close(fd);
	unlink(path);
	*pid = p;
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* the file the stop of child `pid` wrote for the program at va: 1 when it holds exactly `want`
 * (`bytes`), 0 otherwise; removed (a call only to remove it passes 0 bytes) */
static int fs_file_is(pid_t pid, uint64_t va, const uint32_t *want, size_t bytes)
{
	char path[96];
	uint8_t got[256];
	snprintf(path, sizeof path, "/tmp/ariel-flat-slot-%d-%" PRIx64 ".bin", (int)pid, va);
	FILE *f = fopen(path, "rb");
	if (!f)
		return 0;
	size_t r = fread(got, 1, sizeof got, f);
	struct stat st;
	int mode_ok = !fstat(fileno(f), &st) && (st.st_mode & 0777) == 0600;
	fclose(f);
	unlink(path);
	return mode_ok && r == bytes && !memcmp(got, want, bytes);
}

/* the buffer walked in a child (a stop exits 7; its reason in g_log); env "0" sets ARIEL_FLAT_SLOT;
 * with `at`, the child exits 9 when the program's words differ from `same` (12 dwords) */
static int fs_child(uint32_t n, const char *env, const uint32_t *at, const uint32_t *same)
{
	g_log[0] = 0;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		if (env)
			setenv("ARIEL_FLAT_SLOT", env, 1);
		unsigned packets, flips;
		ariel_agc_submit_check(g_arena + FS_BUF, n, &packets, &flips);
		_exit(at && memcmp(at, same, 12 * sizeof *at) ? 9 : 0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void flat_slot_tests(void)
{
	/* the instruction lengths, each word from llvm-mc -mcpu=gfx1013 -show-encoding (2026-11-15) */
	static const struct { const char *what; uint32_t w[2]; unsigned dw; } len[] = {
		{ "v_interp_mov_f32 v8, p10, attr3.w", { 0xc8220f00u, 0 }, 1 },
		{ "v_interp_mov_f32 v70, p10, attr31.x", { 0xc91a7c00u, 0 }, 1 },
		{ "v_mov_b32 v0, 0x12345678 (literal)", { 0x7e0002ffu, 0 }, 2 },
		{ "v_cmpx_nge_f32 0, v1", { 0x7c320280u, 0 }, 1 },
		{ "v_cmp_lt_f32 vcc_lo, 0x40400001, v1 (literal)", { 0x7c0202ffu, 0 }, 2 },
		{ "v_add_f32 v0, 0x40400000, v1 (literal)", { 0x060002ffu, 0 }, 2 },
		{ "v_add_f32_sdwa", { 0x060004f9u, 0 }, 2 },
		{ "v_add_f32_dpp", { 0x060004fau, 0 }, 2 },
		{ "v_add_f32_dpp dpp8", { 0x060004e9u, 0 }, 2 },
		{ "v_madmk_f32 (K)", { 0x40000501u, 0 }, 2 },
		{ "v_madak_f32 (K)", { 0x42000501u, 0 }, 2 },
		{ "v_fmamk_f32 (K)", { 0x58000501u, 0 }, 2 },
		{ "v_fmaak_f32 (K)", { 0x5a000501u, 0 }, 2 },
		{ "v_fmamk_f16 (K)", { 0x6e000501u, 0 }, 2 },
		{ "v_fmaak_f16 (K)", { 0x70000501u, 0 }, 2 },
		{ "v_fma_f32 v0, v1, v2, 2.0 (inline)", { 0xd54b0000u, 0x03d20501u }, 2 },
		{ "v_fma_f32 v0, v1, 0x40400001, v2 (literal in src1)", { 0xd54b0000u, 0x0409ff01u }, 3 },
		{ "v_fma_f32 v0, v1, v2, 0x40400001 (literal in src2)", { 0xd54b0000u, 0x03fe0501u }, 3 },
		{ "v_cmp_lt_f32_e64 s0, v1, 0x40400001", { 0xd4010000u, 0x0001ff01u }, 3 },
		{ "v_pk_fma_f16 v0, v1, v2, 0x40004000", { 0xcc0e4000u, 0x1bfe0501u }, 3 },
		{ "s_setreg_imm32_b32", { 0xba80f801u, 0 }, 2 },
		{ "s_movk_i32 s0, 0x1234", { 0xb0001234u, 0 }, 1 },
		{ "s_mov_b32 s0, 0x12345678 (literal)", { 0xbe8003ffu, 0 }, 2 },
		{ "s_setpc_b64 s[0:1]", { 0xbe802000u, 0 }, 1 },
		{ "s_add_u32 s0, s1, 0x12345678 (literal)", { 0x8000ff01u, 0 }, 2 },
		{ "s_cmp_eq_u32 s0, 0x12345678 (literal)", { 0xbf06ff00u, 0 }, 2 },
		{ "s_endpgm", { 0xbf810000u, 0 }, 1 },
		{ "s_cbranch_execz 1", { 0xbf880001u, 0 }, 1 },
		{ "image_sample, NSA with 1 extra dword", { 0xf0800f12u, 0x00400004u }, 3 },
		{ "image_sample, no NSA", { 0xf0800f10u, 0x00400004u }, 2 },
		{ "s_load_dword", { 0xf4000000u, 0xfa000000u }, 2 },
		{ "buffer_load_dword", { 0xe0300000u, 0x80000000u }, 2 },
		{ "tbuffer_load_format_x", { 0xe8b00000u, 0x80000000u }, 2 },
		{ "global_load_dword", { 0xdc308000u, 0x007d0000u }, 2 },
		{ "ds_read_b32", { 0xd8d80000u, 0x00000001u }, 2 },
		{ "exp null done vm", { 0xf8001890u, 0 }, 2 },
		{ "control: [31:26] 0x30, no gfx10 encoding", { 0xc0000000u, 0 }, 0 },
	};
	for (unsigned k = 0; k < sizeof len / sizeof len[0]; k++) {
		char what[128];
		snprintf(what, sizeof what, "flat slot: the length of %s", len[k].what);
		expect(what, ariel_gfx10_insn_dwords(len[k].w), len[k].dw);
	}

	/* The program: p1 of attribute 0; mov p10 and p20 of attribute 3; mov p10 of attribute 1; a
	 * v_mov_b32 whose literal is the word of "mov p10 attr3.w"; mov p0 of attribute 3; a branch
	 * over the first s_endpgm; mov p10 of attribute 2 (past it); s_endpgm; a word past the end. */
	static const uint32_t orig[12] = { 0xc8000001u, 0xc8220f00u, 0xc8220f01u, 0xc8220400u, 0x7e0002ffu,
					   0xc8220f00u, 0xc8220f02u, 0xbf880001u, 0xbf810000u, 0xc8220900u,
					   0xbf810000u, 0xc8220f00u };
	memset(g_arena, 0, sizeof g_arena);
	uint32_t *prog = (uint32_t *)(((uintptr_t)(g_arena + 3200) + 255u) & ~(uintptr_t)255u);
	uint32_t *prog2 = prog + 64, *prog3 = prog + 128, *prog4 = prog + 192;
	memcpy(prog, orig, sizeof orig);
	memcpy(prog2, orig, sizeof orig);
	memcpy(prog3, orig, sizeof orig);
	uint64_t va = (uint64_t)(uintptr_t)prog, va2 = (uint64_t)(uintptr_t)prog2;
	uint64_t va3 = (uint64_t)(uintptr_t)prog3, va4 = (uint64_t)(uintptr_t)prog4;
	/* attributes 2 and 3 flat (OFFSET 2, 3), 0 and 1 smooth */
	static const uint32_t cntl[4] = { 0x0u, 0x1u, 0x402u, 0x403u };
	static const uint32_t cntl_3smooth[4] = { 0x0u, 0x1u, 0x402u, 0x3u };
	static const uint32_t cntl_0flat[1] = { 0x400u };

	uint32_t n = fs_buffer(va, cntl, 4);
	expect("flat slot control: with ARIEL_FLAT_SLOT=0 the walk passes and nothing is rewritten",
	       fs_child(n, "0", prog, orig), 0);
	expect("flat slot control: without it the same child sees the program changed", fs_child(n, NULL, prog, orig), 9);
	unsigned packets, flips;
	ariel_agc_submit_check(g_arena + FS_BUF, n, &packets, &flips);
	static const uint32_t want[12] = { 0xc8000001u, 0xc8220f02u, 0xc8220f02u, 0xc8220400u, 0x7e0002ffu,
					   0xc8220f00u, 0xc8220f02u, 0xbf880001u, 0xbf810000u, 0xc8220902u,
					   0xbf810000u, 0xc8220f00u };
	static const char *const word[12] = {
		"p1 of attribute 0 untouched", "mov p10 of flat attribute 3 -> p0", "mov p20 of flat attribute 3 -> p0",
		"mov p10 of smooth attribute 1 untouched", "the v_mov_b32", "its literal untouched (decoded, not scanned "
		"word by word)", "mov p0 untouched", "the branch", "the first s_endpgm", "mov p10 of flat attribute 2 "
		"past the first s_endpgm -> p0", "the last s_endpgm", "the word past the end untouched" };
	for (unsigned k = 0; k < 12; k++) {
		char what[160];
		snprintf(what, sizeof what, "flat slot: word %u, %s", k, word[k]);
		expect(what, prog[k], want[k]);
	}
	ariel_agc_submit_check(g_arena + FS_BUF, n, &packets, &flips);
	expect("flat slot: drawn again, the program known, nothing changes", !memcmp(prog, want, sizeof want), 1);

	/* 3A: the program drawn again with attribute 3 smooth stops; control: the same draw with the
	 * first table passes (above), and attribute 0 (read by p1 only) turning flat passes */
	n = fs_buffer(va, cntl_3smooth, 4);
	static char out[8192];
	pid_t pid = 0;
	int rc = fs_child_out(n, out, sizeof out, &pid);
	check_log("flat slot: a rewritten attribute drawn smooth later stops (3A)",
		  rc == 7 && strstr(g_log, "attribute(s) 3 with v_interp_mov P10 / P20, flat at its first draw and "
				   "not flat now") != NULL, g_log);
	/* its record, before the stop: SET_SH_REG at dword 6 (after the 6-dword SET_CONTEXT_REG); the
	 * inputs read with P10 / P20 (1, 2, 3) now and at the first draw; the four reads, three of
	 * them rewritten (their original slots: P10, P20, P10); the program as written (44 bytes) */
	char want3a[512];
	snprintf(want3a, sizeof want3a, "[agcdriver] flat slot 3A: the pixel shader at %#" PRIx64 " (44 bytes), "
		 "SPI_SHADER_PGM_LO_PS set by SET_SH_REG at dword 6 (0xc0027600)\n", va);
	check_log("flat slot 3A: the program and the SET_SH_REG that set PGM_LO_PS", strstr(out, want3a) != NULL, out);
	check_log("flat slot 3A: a smooth input decoded, now and at the first (flat) draw",
		  strstr(out, "[agcdriver] flat slot 3A: SPI_PS_INPUT_CNTL_3 now 0x3 (OFFSET 0x3, DEFAULT_VAL 0, "
			      "FLAT_SHADE 0: smooth); at the first draw 0x403 (OFFSET 0x3, DEFAULT_VAL 0, FLAT_SHADE 1: "
			      "flat)\n") &&
		  strstr(out, "[agcdriver] flat slot 3A: SPI_PS_INPUT_CNTL_1 now 0x1 (OFFSET 0x1, DEFAULT_VAL 0, "
			      "FLAT_SHADE 0: smooth); at the first draw 0x1 (OFFSET 0x1, DEFAULT_VAL 0, FLAT_SHADE 0: "
			      "smooth)\n") &&
		  strstr(out, "[agcdriver] flat slot 3A: SPI_PS_INPUT_CNTL_2 now 0x402 (OFFSET 0x2, DEFAULT_VAL 0, "
			      "FLAT_SHADE 1: flat)") && !strstr(out, "SPI_PS_INPUT_CNTL_0 "), out);
	check_log("flat slot 3A: the reads with their original slots (smooth)",
		  strstr(out, "[agcdriver] flat slot 3A: read at +0x4: v_interp_mov P10 attr3.w, rewritten to P0\n"
			      "[agcdriver] flat slot 3A: read at +0x8: v_interp_mov P20 attr3.w, rewritten to P0\n"
			      "[agcdriver] flat slot 3A: read at +0xc: v_interp_mov P10 attr1.x, as the title wrote it\n"
			      "[agcdriver] flat slot 3A: read at +0x24: v_interp_mov P10 attr2.y, rewritten to P0\n") != NULL,
		  out);
	check_log("flat slot 3A: no s_getpc_b64 / s_setpc_b64 / s_swappc_b64",
		  strstr(out, "[agcdriver] flat slot 3A: s_getpc_b64 0, s_setpc_b64 0, s_swappc_b64 0\n") != NULL, out);
	check_log("flat slot 3A: the file is named before the stop",
		  strstr(out, "(44 bytes, 3 rewritten read(s) put back): /tmp/ariel-flat-slot-") != NULL &&
		  strstr(out, "[stop]") > strstr(out, "put back"), out);
	expect("flat slot 3A: the file holds the program as the title wrote it (smooth), mode 0600",
	       fs_file_is(pid, va, orig, 44), 1);
	expect("flat slot 3A control: the program in memory is the rewritten one", !memcmp(prog, want, 44), 1);

	/* a default input (OFFSET 0x20 | DEFAULT_VAL 2, FLAT_SHADE clear; its .y is 1), PGM_LO_PS set by
	 * LOAD_SH_REG_INDEX: a program with s_getpc_b64 s[4:5] (0xbe841f00), s_setpc_b64 s[4:5]
	 * (0xbe802004) behind a branch, v_interp_mov_f32 v1, p20, attr3.y (0xc8060d01), s_endpgm */
	uint32_t *prog5 = prog + 256;
	static const uint32_t orig5[5] = { 0xbe841f00u, 0xc8060d01u, 0xbf820001u, 0xbe802004u, 0xbf810000u };
	memcpy(prog5, orig5, sizeof orig5);
	uint64_t va5 = (uint64_t)(uintptr_t)prog5;
	static const uint32_t cntl_3default[4] = { 0x0u, 0x1u, 0x402u, 0x220u };
	n = fs_buffer_load(va5, cntl, 4);
	ariel_agc_submit_check(g_arena + FS_BUF, n, &packets, &flips);
	expect("flat slot 3A: the P20 read of the LOAD_SH_REG_INDEX program rewritten", prog5[1], 0xc8060d02u);
	n = fs_buffer_load(va5, cntl_3default, 4);
	rc = fs_child_out(n, out, sizeof out, &pid);
	snprintf(want3a, sizeof want3a, "[agcdriver] flat slot 3A: the pixel shader at %#" PRIx64 " (20 bytes), "
		 "SPI_SHADER_PGM_LO_PS set by LOAD_SH_REG_INDEX at dword 6 (0xc0036300), its pair at %#" PRIx64 "\n",
		 va5, (uint64_t)(uintptr_t)(g_arena + FS_ARRAY));
	check_log("flat slot 3A: a default input stops too", rc == 7 && strstr(g_log, "flat at its first draw and "
		  "not flat now") != NULL, g_log);
	check_log("flat slot 3A: the program and the LOAD_SH_REG_INDEX that set PGM_LO_PS", strstr(out, want3a) != NULL,
		  out);
	check_log("flat slot 3A: a default input decoded (the 0x20 bit, DEFAULT_VAL 2), not smooth",
		  strstr(out, "[agcdriver] flat slot 3A: SPI_PS_INPUT_CNTL_3 now 0x220 (OFFSET 0x20 with the 0x20 bit, "
			      "DEFAULT_VAL 2, FLAT_SHADE 0: default (1,1,1,0)); at the first draw 0x403 (OFFSET 0x3, "
			      "DEFAULT_VAL 0, FLAT_SHADE 1: flat)\n") != NULL, out);
	check_log("flat slot 3A: the read with its original slot (default)",
		  strstr(out, "[agcdriver] flat slot 3A: read at +0x4: v_interp_mov P20 attr3.y, rewritten to P0\n") != NULL,
		  out);
	check_log("flat slot 3A: s_getpc_b64 and s_setpc_b64 found (the setpc behind a branch), no s_swappc_b64",
		  strstr(out, "[agcdriver] flat slot 3A: s_getpc_b64 1 (first at +0), s_setpc_b64 1 (first at +0xc), "
			      "s_swappc_b64 0\n") != NULL, out);
	expect("flat slot 3A: the file holds the program as the title wrote it (default), mode 0600",
	       fs_file_is(pid, va5, orig5, sizeof orig5), 1);
	/* sdk/PROPOSAL-flat-slot-amendment1.md 5A: a passthrough input (0x420: FLAT_SHADE with OFFSET's
	 * bit 5) is not flat. The read rewritten at a true flat draw (0x403) meets it: stops (3A). */
	static const uint32_t cntl_3pass[4] = { 0x0u, 0x1u, 0x402u, 0x423u };
	n = fs_buffer_load(va5, cntl_3pass, 4);
	rc = fs_child_out(n, out, sizeof out, &pid);
	fs_file_is(pid, va5, orig5, 0);         /* the stop's file removed */
	check_log("flat slot passthrough: a read rewritten at a true flat draw (0x403), drawn later with 0x423, stops (3A)",
		  rc == 7 && strstr(g_log, "attribute(s) 3 with v_interp_mov P10 / P20, flat at its first draw and "
				   "not flat now") != NULL, g_log);

	/* title F's program (amendment 1): attributes 2 and 3 read only with P10 / P20 (v_interp_mov_f32
	 * v0, p10, attr2.x 0xc8020800; v1, p20, attr3.x 0xc8060c01; v2, p20, attr2.y 0xc80a0901; v3, p10,
	 * attr3.y 0xc80e0d00; the VINTRP fields above), s_endpgm */
	static const uint32_t orig6[5] = { 0xc8020800u, 0xc8060c01u, 0xc80a0901u, 0xc80e0d00u, 0xbf810000u };
	static const uint32_t want6[5] = { 0xc8020802u, 0xc8060c02u, 0xc80a0902u, 0xc80e0d02u, 0xbf810000u };
	static const uint32_t cntl_pass[4] = { 0x0u, 0x1u, 0x422u, 0x423u };
	static const uint32_t cntl_smooth[4] = { 0x0u, 0x1u, 0x2u, 0x3u };
	static const uint32_t cntl_23flat[4] = { 0x0u, 0x1u, 0x402u, 0x403u };
	static const uint32_t cntl_2pass[4] = { 0x0u, 0x1u, 0x422u, 0x403u };
	uint32_t *prog6 = prog + 320, *prog7 = prog + 384, *prog8 = prog + 448;   /* 256-byte aligned (PGM_LO >> 8) */
	uint64_t va6 = (uint64_t)(uintptr_t)prog6, va7 = (uint64_t)(uintptr_t)prog7, va8 = (uint64_t)(uintptr_t)prog8;
	memcpy(prog6, orig6, sizeof orig6);
	memcpy(prog7, orig6, sizeof orig6);
	/* first drawn with passthrough inputs (0x422 / 0x423): no flat-slot line in a child, and in this
	 * process the program's words unchanged */
	n = fs_buffer(va6, cntl_pass, 4);
	rc = fs_child_out(n, out, sizeof out, &pid);
	check_log("flat slot passthrough: a first draw with 0x422 / 0x423 passes with no flat-slot line",
		  rc == 0 && !strstr(out, "[agcdriver] flat slot"), out);
	ariel_agc_submit_check(g_arena + FS_BUF, n, &packets, &flips);
	expect("flat slot passthrough: its P10 / P20 reads left as the title wrote them", !memcmp(prog6, orig6, sizeof orig6),
	       1);
	/* the same program drawn later with smooth inputs (0x2 / 0x3): not a change of kind, passes */
	n = fs_buffer(va6, cntl_smooth, 4);
	rc = fs_child(n, NULL, NULL, NULL);
	check_log("flat slot passthrough: the same program drawn later with smooth 0x2 / 0x3 does not stop", rc == 0, g_log);
	/* 3A otherwise unchanged: the same program drawn later true flat (0x402 / 0x403) stops */
	n = fs_buffer(va6, cntl_23flat, 4);
	rc = fs_child_out(n, out, sizeof out, &pid);
	fs_file_is(pid, va6, orig6, 0);
	check_log("flat slot passthrough: the same program drawn later true flat (0x402 / 0x403) stops (3A)",
		  rc == 7 && strstr(g_log, "attribute(s) 2 3 with v_interp_mov P10 / P20, not flat at its first draw and "
				   "flat now") != NULL, g_log);
	/* rewritten at a true flat draw (0x402 / 0x403), drawn later with attribute 2 passthrough (0x422):
	 * stops (3A), attribute 2 named */
	n = fs_buffer(va7, cntl_23flat, 4);
	ariel_agc_submit_check(g_arena + FS_BUF, n, &packets, &flips);
	expect("flat slot: true flat 0x402 / 0x403, the four reads rewritten to P0", !memcmp(prog7, want6, sizeof want6), 1);
	n = fs_buffer(va7, cntl_2pass, 4);
	rc = fs_child_out(n, out, sizeof out, &pid);
	fs_file_is(pid, va7, orig6, 0);
	check_log("flat slot passthrough: rewritten at 0x402, drawn later with 0x422, stops (3A)",
		  rc == 7 && strstr(g_log, "attribute(s) 2 with v_interp_mov P10 / P20, flat at its first draw and "
				   "not flat now") != NULL, g_log);
	/* 6A as approved: rewritten at a true flat draw (0x402 / 0x403), attribute 2 later a default
	 * input. prog7's rewritten reads of attribute 2 are .x and .y: DEFAULT_VAL 1 (0,0,0,1) is 0 on
	 * both and passes; DEFAULT_VAL 3 (1,1,1,1) stops. A program reading attribute 2 on .w only
	 * (v_interp_mov_f32 v0, p10, attr2.w 0xc8020b00): DEFAULT_VAL 1 stops, DEFAULT_VAL 2 (1,1,1,0)
	 * passes. FP16_INTERP_MODE (0x80000) on a default input whose constant is 0 there: stops, named. */
	static const uint32_t cntl_2def1[4] = { 0x0u, 0x1u, 0x120u, 0x403u };
	static const uint32_t cntl_2def3[4] = { 0x0u, 0x1u, 0x320u, 0x403u };
	static const uint32_t cntl_2def2[4] = { 0x0u, 0x1u, 0x220u, 0x403u };
	static const uint32_t cntl_2def1h[4] = { 0x0u, 0x1u, 0x80120u, 0x403u };
	n = fs_buffer(va7, cntl_2def1, 4);
	rc = fs_child_out(n, out, sizeof out, &pid);
	fs_file_is(pid, va7, orig6, 0);
	check_log("flat slot default: rewritten at 0x402, drawn later with 0x120 on .x / .y (constant 0), continues",
		  rc == 0, g_log);
	n = fs_buffer(va7, cntl_2def3, 4);
	rc = fs_child_out(n, out, sizeof out, &pid);
	fs_file_is(pid, va7, orig6, 0);
	check_log("flat slot default: rewritten at 0x402, drawn later with 0x320 (constant 1), stops (3A)",
		  rc == 7 && strstr(g_log, "attribute(s) 2 with v_interp_mov P10 / P20, flat at its first draw and "
				   "not flat now") != NULL, g_log);
	n = fs_buffer(va7, cntl_2def1h, 4);
	rc = fs_child_out(n, out, sizeof out, &pid);
	fs_file_is(pid, va7, orig6, 0);
	check_log("flat slot default: an FP16_INTERP_MODE input at a rewritten read stops, named fp16",
		  rc == 7 && strstr(g_log, "attribute(s) 2 with v_interp_mov P10 / P20, flat at its first draw and not "
				   "flat now; attribute(s) 2 now with FP16_INTERP_MODE (fp16, not classified") != NULL &&
		  strstr(out, "SPI_PS_INPUT_CNTL_2 now 0x80120 (OFFSET 0x20 with the 0x20 bit, DEFAULT_VAL 1, FLAT_SHADE 0, "
			      "FP16_INTERP_MODE 1: default (0,0,0,1))") != NULL, g_log);
	uint32_t *prog9 = prog + 512;
	uint64_t va9 = (uint64_t)(uintptr_t)prog9;
	prog9[0] = 0xc8020b00u, prog9[1] = 0xbf810000u;
	n = fs_buffer(va9, cntl_23flat, 4);
	ariel_agc_submit_check(g_arena + FS_BUF, n, &packets, &flips);
	expect("flat slot default: the .w read rewritten at 0x402", prog9[0], 0xc8020b02u);
	n = fs_buffer(va9, cntl_2def1, 4);
	rc = fs_child_out(n, out, sizeof out, &pid);
	fs_file_is(pid, va9, prog9, 0);
	check_log("flat slot default: rewritten at 0x402, drawn later with 0x120 on .w (constant 1), stops (3A)",
		  rc == 7 && strstr(g_log, "attribute(s) 2 with v_interp_mov P10 / P20, flat at its first draw and "
				   "not flat now") != NULL, g_log);
	n = fs_buffer(va9, cntl_2def2, 4);
	rc = fs_child_out(n, out, sizeof out, &pid);
	fs_file_is(pid, va9, prog9, 0);
	check_log("flat slot default: rewritten at 0x402, drawn later with 0x220 on .w (constant 0), continues",
		  rc == 0, g_log);

	/* fp16 and a smooth attribute at the same draw: the reason names both, and the fp16 one */
	static const uint32_t cntl_2h3s[4] = { 0x0u, 0x1u, 0x80120u, 0x3u };
	n = fs_buffer(va7, cntl_2h3s, 4);
	rc = fs_child_out(n, out, sizeof out, &pid);
	fs_file_is(pid, va7, orig6, 0);
	check_log("flat slot default: fp16 (attribute 2) and smooth (attribute 3) at one draw, the reason names both",
		  rc == 7 && strstr(g_log, "attribute(s) 2 3 with v_interp_mov P10 / P20, flat at its first draw and not "
				   "flat now; attribute(s) 2 now with FP16_INTERP_MODE (fp16, not classified") != NULL, g_log);
	/* mixed channels: attribute 2 read on .x (constant 0 under 0x120) and on .w (constant 1), in
	 * both orders (v_interp_mov_f32 v0, p10, attr2.x 0xc8020800; v1, p10, attr2.w 0xc8060b00):
	 * each rewritten at 0x402, later 0x120, stops (a check of only the first or only the last read
	 * would pass one of them) */
	static const uint32_t mixed[2][3] = { { 0xc8020800u, 0xc8060b00u, 0xbf810000u },
					      { 0xc8060b00u, 0xc8020800u, 0xbf810000u } };
	for (unsigned k = 0; k < 2; k++) {
		uint32_t *pm = prog + 640 + 64 * k;     /* 256-byte aligned */
		uint64_t vam = (uint64_t)(uintptr_t)pm;
		memcpy(pm, mixed[k], sizeof mixed[k]);
		n = fs_buffer(vam, cntl_23flat, 4);
		ariel_agc_submit_check(g_arena + FS_BUF, n, &packets, &flips);
		n = fs_buffer(vam, cntl_2def1, 4);
		rc = fs_child_out(n, out, sizeof out, &pid);
		fs_file_is(pid, vam, mixed[k], 0);
		char what[160];
		snprintf(what, sizeof what, "flat slot default: attribute 2 on %s, rewritten at 0x402, later 0x120, stops (3A)",
			 k ? ".w then .x" : ".x then .w");
		check_log(what, (pm[0] & 0xffu) == 2u && (pm[1] & 0xffu) == 2u && rc == 7 &&
			  strstr(g_log, "attribute(s) 2 with v_interp_mov P10 / P20, flat at its first draw and not flat "
					"now") != NULL, g_log);
	}
	/* an fp16 input keeps 1A: FLAT_SHADE with OFFSET's bit 5 is "a half not produced" there, not
	 * passthrough (agc_shader.c interp_value, 0x80420 | OFFSET | FLAT_SHADE); first drawn with
	 * 0x80422 (attribute 2) and 0x403, all four reads rewritten as before amendment 1 */
	static const uint32_t cntl_2fp16[4] = { 0x0u, 0x1u, 0x80422u, 0x403u };
	uint32_t *prog10 = prog + 576;                  /* 256-byte aligned */
	uint64_t va10 = (uint64_t)(uintptr_t)prog10;
	memcpy(prog10, orig6, sizeof orig6);
	n = fs_buffer(va10, cntl_2fp16, 4);
	ariel_agc_submit_check(g_arena + FS_BUF, n, &packets, &flips);
	expect("flat slot fp16: a first draw with 0x80422 (fp16, FLAT_SHADE) rewrites its reads as before (1A)",
	       !memcmp(prog10, want6, sizeof want6), 1);

	/* title H's inputs (0x402..0x407, true flat): each P10 read of attributes 2..7 rewritten, as before
	 * (v_interp_mov_f32 v0, p10, attrN.x = 0xc8020000 | N << 10) */
	static const uint32_t cntl_h[8] = { 0x0u, 0x1u, 0x402u, 0x403u, 0x404u, 0x405u, 0x406u, 0x407u };
	for (unsigned a = 2; a < 8; a++)
		prog8[a - 2] = 0xc8020000u | a << 10;
	prog8[6] = 0xbf810000u;
	n = fs_buffer(va8, cntl_h, 8);
	rc = fs_child_out(n, out, sizeof out, &pid);
	char wanth[256];
	snprintf(wanth, sizeof wanth, "[agcdriver] flat slot: the pixel shader at %#" PRIx64 " (28 bytes): 6 v_interp_mov "
		 "P10 / P20 -> P0 on flat attribute(s) 2 3 4 5 6 7 (sdk/PROPOSAL-flat-slot.md)\n", va8);
	check_log("flat slot: title H's inputs (0x402..0x407) rewritten as before, its line", rc == 0 && strstr(out, wanth),
		  out);
	ariel_agc_submit_check(g_arena + FS_BUF, n, &packets, &flips);
	bool h_ok = prog8[6] == 0xbf810000u;
	for (unsigned a = 2; a < 8; a++)
		h_ok = h_ok && prog8[a - 2] == (0xc8020002u | a << 10);
	expect("flat slot: title H's inputs (0x402..0x407), the six P10 reads on P0", h_ok, 1);
	static const uint32_t cntl_0too[4] = { 0x400u, 0x1u, 0x402u, 0x403u };
	n = fs_buffer(va, cntl_0too, 4);
	expect("flat slot control: attribute 0 (no v_interp_mov) turning flat passes", fs_child(n, NULL, NULL, NULL), 0);

	/* the reverse: first drawn with no flat input (not scanned, nothing rewritten), then with
	 * attribute 3 flat: stops; control: then with attribute 0 flat only, passes */
	n = fs_buffer(va2, NULL, 0);
	ariel_agc_submit_check(g_arena + FS_BUF, n, &packets, &flips);
	expect("flat slot: no flat input, nothing rewritten", !memcmp(prog2, orig, sizeof orig), 1);
	n = fs_buffer(va2, cntl, 4);
	rc = fs_child(n, NULL, NULL, NULL);
	check_log("flat slot: a program first drawn smooth, now with its P10 reads flat, stops (3A)",
		  rc == 7 && strstr(g_log, "not flat at its first draw and flat now") != NULL, g_log);
	n = fs_buffer(va2, cntl_0flat, 1);
	expect("flat slot control: the same program with only attribute 0 flat passes", fs_child(n, NULL, NULL, NULL), 0);

	/* the title uploads the same code at the same address again: scanned and rewritten again */
	n = fs_buffer(va, cntl, 4);
	memcpy(prog, orig, sizeof orig);
	ariel_agc_submit_check(g_arena + FS_BUF, n, &packets, &flips);
	expect("flat slot: the code uploaded again is rewritten again", !memcmp(prog, want, sizeof want), 1);

	/* an encoding the scan does not know stops; control: the same program with no flat input is
	 * not scanned and passes */
	prog3[4] = 0xc0000000u;
	n = fs_buffer(va3, cntl, 4);
	rc = fs_child(n, NULL, NULL, NULL);
	check_log("flat slot: an unknown encoding stops with the program and the word",
		  rc == 7 && strstr(g_log, "an encoding the flat-slot scan does not know at +0x10 (0xc0000000)") != NULL,
		  g_log);
	n = fs_buffer(va3, NULL, 0);
	expect("flat slot control: the same program with no flat input passes", fs_child(n, NULL, NULL, NULL), 0);

	/* a program with no end in GPU-visible memory stops (the arena's end) */
	for (uint32_t *w = prog4; w < g_arena + 4096; w++)
		*w = 0xbf800000u;               /* s_nop */
	n = fs_buffer(va4, cntl, 4);
	rc = fs_child(n, NULL, NULL, NULL);
	check_log("flat slot: a program running past GPU-visible memory stops",
		  rc == 7 && strstr(g_log, "runs past GPU-visible memory") != NULL, g_log);
	/* the visible part ending inside a 4 KiB page, a v_interp_mov of attribute 44 (0xc822b000,
	 * VINTRP, ATTR 44, P10) the first word past it: the scan stops at the visible end, it does not
	 * read the word (it did when a page was kept after one visible word, the run-to-run failure of
	 * 2026-11-16: the word after the old 64-byte-aligned arena was the low half of g_log) */
	g_visible_end = g_arena + 4096 - 16;
	*g_visible_end = 0xc822b000u;
	rc = fs_child(n, NULL, NULL, NULL);
	g_visible_end = NULL;
	check_log("flat slot: a visible end inside a page stops the scan there, the word past it unread",
		  rc == 7 && strstr(g_log, "runs past GPU-visible memory") != NULL && !strstr(g_log, "attribute 44"),
		  g_log);
	printf("[agcsubmit] flat slot: flat P10 / P20 reads rewritten once, smooth and decoded words untouched, "
	       "a flat / smooth change and an unknown encoding stop\n");
}

/*
 * research/libSceAgc-tessellation-notes.md, option A2: a draw with HS_EN (bit 2) in the
 * VGT_SHADER_STAGES_EN (context 0x2d5) its buffer wrote. The buffer: SET_CONTEXT_REG 0x2d5 =
 * stages, VGT_LS_HS_CONFIG (0x2d6) = 0x304 (written with it), DRAW_INDEX_AUTO. The child exits 7 on
 * a stop, else 10 + the tessellated draws counted.
 */
unsigned ariel_agc_submit_tess_draws(void);

static int tess_child(uint32_t stages, bool ring)
{
	uint32_t *b = g_arena + FS_BUF, n = 0;
	b[n++] = 0xc0026900u, b[n++] = 0x2d5u, b[n++] = stages, b[n++] = 0x304u;
	b[n++] = 0xc0012d00u, b[n++] = 3, b[n++] = 2;
	g_log[0] = 0;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		g_tf_ring = ring ? (uint64_t)(uintptr_t)(g_arena + 3000) : 0;
		unsigned packets, flips;
		ariel_agc_submit_check(b, n, &packets, &flips);
		ariel_agc_submit_check(b, n, &packets, &flips);
		_exit(10 + (int)ariel_agc_submit_tess_draws());
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void tess_tests(void)
{
	/* LS_EN on (1), HS_EN, ES_EN = DS (2 << 3): RADV's stages for a tessellated draw
	 * (radv_cmd_buffer.c:3937-3945); the control clears HS_EN only */
	const uint32_t tess = 0x1u | 1u << 2 | 2u << 3, flat = 0x1u | 2u << 3;
	/* since 2026-12-11 no option is needed: a ring is the only condition */
	expect("tess: with a factor ring the draw passes with no option, counted in each of the two walks",
	       tess_child(tess, true), 12);
	int rc = tess_child(tess, false);
	check_log("tess: a title that set no factor ring stops by name, and no message names --allow-tess",
		  rc == 7 && strstr(g_log, "the title set no factor ring (sceAgcDriverSetTFRing)") != NULL &&
		  !strstr(g_log, "--allow-tess"), g_log);
	expect("tess control: the same buffer without HS_EN passes without a ring, none counted", tess_child(flat, false), 10);
	expect("tess control: with a ring, the buffer without HS_EN is not counted", tess_child(flat, true), 10);
	printf("[agcsubmit] tess: a draw with HS_EN passes with a factor ring and no option, stops by name without "
	       "one; the same buffer without HS_EN passes uncounted\n");
}

/*
 * The report of a graphics buffer that does not finish names every tessellated draw it holds
 * (libs/agc_submit.c print_tess; title D's tess5, 2026-12-09). The buffer, with a
 * factor ring: VGT_SHADER_STAGES_EN with HS_EN and VGT_LS_HS_CONFIG 0x304, a draw at dword 4 and
 * one at 7; HS_EN cleared, a draw at 13; HS_EN again, a draw at 19 (dwords counted from `base`,
 * returned). How it stops (mode):
 *   TL_CUT     an interrupt release after the draws whose mark never arrives (the 2 s cut stop);
 *   TL_FENCE   the fence does not signal (the 2 s fence stop);
 *   TL_FAILED  the fence wait answers an error (-5: "the fence wait failed", run_job);
 *   TL_HOLD    the buffer opens with a 64-bit wait carried on the CPU on a label that stays 0, and
 *              the fence wait of the part before it answers -5 (the same stop, in hold_poll).
 * `extra` more tessellated draws after the four (the bound); with `jump` TL_CALL, a call to a 3-dword
 * target at arena dword TL_TARGET holding one more draw (the tessellated draw in a jump target);
 * with TL_CHAIN, a chain to that target, which then also holds TL_CUT's release (the cut in a jump
 * target), its size in dwords left in g_tl_target_dw. The table
 * of lists (agc_submit.c g_tess_lists): `finished` copies of the buffer first walked by the tests'
 * walk, then handed over and carried out (the fence signals), so each takes a list and must give
 * it back; `held` lists taken first as walks in flight would (ariel_agc_submit_tess_lists_hold). The child's output in a file,
 * returned in text; its exit status returned.
 */
enum { TL_CUT, TL_FENCE, TL_FAILED, TL_HOLD };
enum { TL_NOJUMP, TL_CALL, TL_CHAIN };
#define TL_TARGET 3100u
#define TL_LABEL  2100u                 /* the TL_HOLD wait's label, 8-byte aligned */
static uint32_t g_tl_target_dw;
/* with g_tl_indirect: after the draws (TL_IND_AFTER) or alone, the buffer's only draw at dword 8
 * and the run's first tessellated one (TL_IND_ALONE), SET_BASE at arena dword TL_ARGS and a
 * tessellated DRAW_INDEX_INDIRECT_MULTI (offset 0x10, count 4 read from TL_COUNT, which holds 3,
 * stride 20); g_tl_base / g_tl_count_va, when not 0, put SET_BASE / the count elsewhere */
enum { TL_IND_NONE, TL_IND_AFTER, TL_IND_ALONE };
static int g_tl_indirect;
static uint64_t g_tl_base, g_tl_count_va;
#define TL_ARGS  3500u
#define TL_COUNT 3600u
static int tess_list_child(int mode, unsigned extra, int jump, unsigned finished, unsigned held, unsigned *base,
			   char *text, size_t size)
{
	const uint32_t tess = 0x1u | 1u << 2 | 2u << 3, flat = 0x1u | 2u << 3;
	uint32_t *b = g_arena + FS_BUF, n = 0;
	memset(g_arena, 0, sizeof g_arena);
	struct cb c;
	memset(&c, 0, sizeof c);
	if (mode == TL_HOLD) {
		c.bottom = c.cursor_up = b;
		c.top = c.cursor_down = b + 64;
		sceAgcDcbWaitRegMem(&c, 1, 5, 0, 0, g_arena + TL_LABEL, 1, ~0ull, 400);
		n = (uint32_t)(c.cursor_up - b);
	}
	*base = n;
	b[n++] = 0xc0026900u, b[n++] = 0x2d5u, b[n++] = tess, b[n++] = 0x304u;
	if (g_tl_indirect == TL_IND_ALONE)
		goto indirect;
	b[n++] = 0xc0012d00u, b[n++] = 3, b[n++] = 2;                       /* base + 4 */
	b[n++] = 0xc0012d00u, b[n++] = 3, b[n++] = 2;                       /* base + 7 */
	b[n++] = 0xc0016900u, b[n++] = 0x2d5u, b[n++] = flat;
	b[n++] = 0xc0012d00u, b[n++] = 3, b[n++] = 2;                       /* base + 13: not tessellated */
	b[n++] = 0xc0016900u, b[n++] = 0x2d5u, b[n++] = tess;
	b[n++] = 0xc0012d00u, b[n++] = 3, b[n++] = 2;                       /* base + 19 */
	for (unsigned k = 0; k < extra; k++)
		b[n++] = 0xc0012d00u, b[n++] = 3, b[n++] = 2;
indirect:
	if (g_tl_indirect) {
		static const uint32_t k_args[9] = { 99, 99, 99, 99, 36, 2, 6, 0xfffffffdu, 1 };
		memcpy(g_arena + TL_ARGS, k_args, sizeof k_args);
		g_arena[TL_COUNT] = 3;
		uint64_t av = g_tl_base ? g_tl_base : (uint64_t)(uintptr_t)(g_arena + TL_ARGS);
		uint64_t cv = g_tl_count_va ? g_tl_count_va : (uint64_t)(uintptr_t)(g_arena + TL_COUNT);
		b[n++] = 0xc0021100u, b[n++] = 1u, b[n++] = (uint32_t)av, b[n++] = (uint32_t)(av >> 32);
		b[n++] = 0xc0083800u, b[n++] = 0x10u, b[n++] = 0, b[n++] = 0, b[n++] = 1u << 30, b[n++] = 4u;
		b[n++] = (uint32_t)cv, b[n++] = (uint32_t)(cv >> 32), b[n++] = 20u, b[n++] = 0;
	}
	if (jump) {
		/* INDIRECT_BUFFER, CHAIN [20] clear (a call) or set (a chain): the target's draw runs with
		 * the state set above */
		uint64_t t = (uint64_t)(uintptr_t)(g_arena + TL_TARGET);
		g_arena[TL_TARGET] = 0xc0012d00u, g_arena[TL_TARGET + 1] = 3, g_arena[TL_TARGET + 2] = 2;
		g_tl_target_dw = 3;
		if (jump == TL_CHAIN && mode == TL_CUT) {
			c.bottom = c.cursor_up = g_arena + TL_TARGET + 3;
			c.top = c.cursor_down = g_arena + TL_TARGET + 64;
			sceAgcCbReleaseMem(&c, 0x28, 0, 1, 3, g_arena + 2084, 2, 0, 0, 1, 2, 0x1234567);
			g_tl_target_dw = (uint32_t)(c.cursor_up - (g_arena + TL_TARGET));
		}
		b[n++] = 0xc0023f00u, b[n++] = (uint32_t)t, b[n++] = (uint32_t)(t >> 32);
		b[n++] = g_tl_target_dw | (jump == TL_CHAIN ? 1u << 20 : 0u);
	}
	if (mode == TL_CUT && jump != TL_CHAIN) {
		c.bottom = c.cursor_up = b + n;
		c.top = c.cursor_down = b + n + 64;
		sceAgcCbReleaseMem(&c, 0x28, 0, 1, 3, g_arena + 2084, 2, 0, 0, 1, 2, 0x1234567);
		n = (uint32_t)(c.cursor_up - b);
	}
	char out[] = "/tmp/test_agc_submit_tess_XXXXXX";
	int fd = mkstemp(out);
	if (fd < 0)
		return -2;
	close(fd);
	g_log[0] = 0;
	memset(g_labels, 0, sizeof g_labels);
	g_wait_rc = mode == TL_FENCE ? 1 : mode == TL_CUT ? 0 : -5;
	g_lost_mark = mode == TL_CUT ? 0 : -1;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		g_tf_ring = (uint64_t)(uintptr_t)(g_arena + 3000);
		if (!freopen(out, "w", stdout))
			_exit(3);
		alarm(10);              /* a stop that never comes fails the case, not the run */
		struct agc_submit_packet pk = { b, n, 0, { 0 } };
		if (ariel_agc_submit_tess_lists_hold(held) != held)
			_exit(4);
		if (finished) {
			int rc = g_wait_rc;
			g_wait_rc = 0;
			unsigned packets, flips;
			for (unsigned k = 0; k < finished; k++)       /* the tests' walks give theirs back too */
				ariel_agc_submit_check(b, n, &packets, &flips);
			for (unsigned k = 0; k < finished; k++)
				sceAgcDriverSubmitDcb(&pk);
			ariel_agc_submit_drain();
			g_wait_rc = rc;
		}
		sceAgcDriverSubmitDcb(&pk);
		ariel_agc_submit_drain();
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	g_wait_rc = 0;
	g_lost_mark = -1;
	FILE *f = fopen(out, "r");
	size_t got = f ? fread(text, 1, size - 1, f) : 0;
	text[got] = 0;
	if (f)
		fclose(f);
	unlink(out);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* the report's tessellated-draw lines naming dword `at` (not the walk's own lines) */
static unsigned tess_lines_at(const char *text, unsigned at)
{
	char want[48];
	snprintf(want, sizeof want, " at dword %u (", at);
	unsigned seen = 0;
	for (const char *s = text; (s = strstr(s, "[agcdriver] graphics queue buffer #")); s++) {
		const char *eol = strchr(s, '\n');
		const char *t = strstr(s, ": tessellated draw ");
		const char *a = strstr(s, want);
		seen += t && a && (!eol || (t < eol && a < eol));
	}
	return seen;
}

static void tess_list_tests(void)
{
	static char text[32768];
	static const struct { int mode; const char *how, *stop; } k_modes[] = {
		{ TL_CUT, "its cut not reached in 2 s", "the GPU did not reach a cut in 2 s" },
		{ TL_FENCE, "its fence not signalled", "the submission's fence did not signal in 2 s" },
		{ TL_FAILED, "its fence wait failed", "the fence wait failed (-5)" },
		{ TL_HOLD, "its fence wait failed during a hold on the CPU", "the fence wait failed (-5)" },
	};
	char what[192], ring[96];
	unsigned base;
	snprintf(ring, sizeof ring, "factor ring %#" PRIx64 " 0x3fff8 bytes", (uint64_t)(uintptr_t)(g_arena + 3000));
	for (unsigned m = 0; m < sizeof k_modes / sizeof k_modes[0]; m++) {
		const char *how = k_modes[m].how;
		int rc = tess_list_child(k_modes[m].mode, 0, false, 0, 0, &base, text, sizeof text);
		snprintf(what, sizeof what, "tess list: a buffer stopped with %s names its three tessellated draws "
			 "(dwords 4, 7, 19 from %u), not the draw at 13", how, base);
		check_log(what, rc == 7 && strstr(text, k_modes[m].stop) && strstr(text, "3 tessellated draw(s) (HS_EN) in it\n") &&
			  tess_lines_at(text, base + 4) == 1 && tess_lines_at(text, base + 7) == 1 &&
			  tess_lines_at(text, base + 19) == 1 && tess_lines_at(text, base + 13) == 0, text);
		/* the fields are the walk line's: stages 0x15, VGT_LS_HS_CONFIG 0x304 written, VGT_TF_PARAM not */
		const char *l = strstr(text, "(HS_EN) in it\n");
		l = l ? strstr(l, ": tessellated draw ") : NULL;
		const char *eol = l ? strchr(l, '\n') : NULL;
		char line[512] = "";
		if (l && eol && (size_t)(eol - l) < sizeof line)
			memcpy(line, l, (size_t)(eol - l)), line[eol - l] = 0;
		snprintf(what, sizeof what, "tess fields: with %s, a listed draw carries the walk line's state", how);
		check_log(what, strstr(line, "stages 0x15, program LS 0 HS 0 (0: not written here), VGT_LS_HS_CONFIG "
					  "0x304, VGT_TF_PARAM not written") && strstr(line, ring), text);
	}
	/* a tessellated draw in a jump target: its dword in the target, the target named */
	int rc = tess_list_child(TL_FENCE, 0, true, 0, 0, &base, text, sizeof text);
	char tgt[96];
	snprintf(tgt, sizeof tgt, ": tessellated draw 3 at dword 0 of the jump target %#" PRIx64 " (0xc0012d00): stages 0x15",
		 (uint64_t)(uintptr_t)(g_arena + TL_TARGET));
	check_log("tess jump: a draw in a called target is listed at its dword in the target, the target named",
		  rc == 7 && strstr(text, "4 tessellated draw(s) (HS_EN) in it\n") && strstr(text, tgt), text);
	/* the bound: 3 + 30 tessellated draws, 32 listed, the one past it counted */
	rc = tess_list_child(TL_FENCE, 30, false, 0, 0, &base, text, sizeof text);
	unsigned listed = 0;
	for (const char *s = strstr(text, "(HS_EN) in it\n"); s && (s = strstr(s, ": tessellated draw ")); s++)
		listed++;
	check_log("tess bound: 33 tessellated draws in a stopped buffer, 32 listed and 1 counted",
		  rc == 7 && strstr(text, "33 tessellated draw(s) (HS_EN) in it\n") && listed == 32 &&
		  strstr(text, "1 more tessellated draw(s) not kept (Ariel's bound of 32 per buffer)\n"), text);
	/* the table's lifecycle: 20 tessellated buffers carried out (more than its 16 lists), then one
	 * that stops; each finished job gave its list back, so the stop's list is whole (control:
	 * test_agc_submit_m22, AGC_TESS_MUTATION 3, never gives a list back: the 17th buffer gets none) */
	rc = tess_list_child(TL_FENCE, 0, false, 20, 0, &base, text, sizeof text);
	check_log("tess table: after 20 tessellated buffers carried out, the 21st, stopped, lists its three draws",
		  rc == 7 && strstr(text, "graphics queue buffer #21: 3 tessellated draw(s) (HS_EN) in it\n") &&
		  tess_lines_at(text, 4) == 1 && tess_lines_at(text, 7) == 1 && tess_lines_at(text, 19) == 1, text);
	/* the table full on purpose: the draws counted, the report says none were kept */
	rc = tess_list_child(TL_FENCE, 0, false, 0, 16, &base, text, sizeof text);
	check_log("tess full: with the 16 lists held, a stopped buffer's draws are counted and none kept",
		  rc == 7 && strstr(text, "graphics queue buffer #1: 3 tessellated draw(s) (HS_EN) in it, none kept "
				    "(Ariel's table of 16 lists was full)\n") && tess_lines_at(text, 4) == 0, text);
	printf("[agcsubmit] tess list: a stopped graphics buffer names each of its tessellated draws\n");
}

/*
 * The report of a graphics buffer that does not finish also names every jump it holds (libs/
 * agc_submit.c print_jumps; title D's tess7, 2026-12-09: a tessellated draw "at dword 971 of the
 * jump target" and a cut not reached, with nothing placing one against the other): each jump's
 * dword, its target, its size and the cuts before it; each listed tessellated draw names the cuts
 * before it and, in a jump target, the dword of the jump in the buffer handed over that leads
 * there; a cut in a jump target is named with it. Buffers of tess_list_child: a call at dword 22
 * to a target with one tessellated draw, stopped at its cut (the release after the call), at its
 * fence and at a failed fence wait (as tess_list_tests); a chain at dword 22 to a target with the
 * draw and the release, stopped at its cut. Control: test_agc_submit_m28 (AGC_JUMPS_MUTATION 1)
 * neither lists nor traces calls: the two call checks of each of the three stops fail (6).
 * The stop also reads an indirect draw's count and arguments again (print_tess, "now"); only the
 * run's first tessellated draw has them read at walk time (control: test_agc_submit_m27); a count
 * written after the walk shows the stop's read is its own; a count or arguments in no mapping read
 * "unreadable" (control: test_agc_submit_m17).
 */
static void tess_jump_tests(void)
{
	static char text[32768];
	char want[256];
	unsigned base;
	const uint64_t t = (uint64_t)(uintptr_t)(g_arena + TL_TARGET);
	static const struct { int mode; const char *how, *place; } k_stops[] = {
		{ TL_FENCE, "its fence not signalled", "after the last cut" },
		{ TL_FAILED, "its fence wait failed", "after the last cut" },
		{ TL_CUT, "its cut not reached", "before cut 0" },  /* last: the control below reads its text */
	};
	char what[192], tail[128];
	int rc = 0;
	const char *l, *eol;
	for (unsigned m = 0; m < sizeof k_stops / sizeof k_stops[0]; m++) {
		const char *place = k_stops[m].place;
		rc = tess_list_child(k_stops[m].mode, 0, TL_CALL, 0, 0, &base, text, sizeof text);
		snprintf(want, sizeof want, "[agcdriver] graphics queue buffer #1: 1 jump(s) (INDIRECT_BUFFER) in it\n"
			 "[agcdriver] graphics queue buffer #1: jump 0 at dword 22: a call to %#" PRIx64 ", 3 dwords; %s\n",
			 t, place);
		snprintf(what, sizeof what, "tess jumps: a buffer stopped with %s lists the call at dword 22 with its "
			 "target, %s", k_stops[m].how, place);
		check_log(what, rc == 7 && strstr(text, want), text);
		snprintf(want, sizeof want, ": tessellated draw 3 at dword 0 of the jump target %#" PRIx64 " (0xc0012d00): ", t);
		l = strstr(text, want);
		eol = l ? strchr(l, '\n') : NULL;
		int tl = snprintf(tail, sizeof tail, "; %s, reached through the jump at dword 22 of the buffer handed over",
				  place);
		snprintf(what, sizeof what, "tess jumps: with %s, the draw in the called target names the call at dword "
			 "22 that leads to it", k_stops[m].how);
		check_log(what, rc == 7 && eol && eol - l > tl && !strncmp(eol - tl, tail, (size_t)tl), text);
	}
	check_log("tess jumps control: a draw in the buffer handed over names its cut only",
		  rc == 7 && strstr(text, ": tessellated draw 0 at dword 4 (0xc0012d00): ") &&
		  strstr(text, "VGT_TESS_DISTRIBUTION not written; before cut 0\n[agcdriver] graphics queue buffer #1: "
			       "tessellated draw 1 at"),
		  text);
	rc = tess_list_child(TL_CUT, 0, TL_CHAIN, 0, 0, &base, text, sizeof text);
	/* an interrupt release's cut lies after the packet (agc_submit.c new_cut's end): dword 3 + 8 */
	snprintf(want, sizeof want, "[agcdriver] buffer #1: cut 0 of 1 (dword %u of the jump target %#" PRIx64 ") not "
		 "reached in 2 s\n", g_tl_target_dw, t);
	check_log("tess jumps: a cut in a chained target is named with its target", rc == 7 && strstr(text, want), text);
	snprintf(want, sizeof want, "[agcdriver] graphics queue buffer #1: jump 0 at dword 22: a chain to %#" PRIx64 ", %u "
		 "dwords; before cut 0\n", t, g_tl_target_dw);
	check_log("tess jumps: the chain at dword 22 is listed with its target and size, before cut 0",
		  rc == 7 && g_tl_target_dw == 11 && strstr(text, want), text);
	snprintf(want, sizeof want, ": tessellated draw 3 at dword 0 of the jump target %#" PRIx64 " (0xc0012d00): ", t);
	l = strstr(text, want);
	eol = l ? strchr(l, '\n') : NULL;
	check_log("tess jumps: the draw in the chained target names the chain at dword 22",
		  rc == 7 && eol && eol - l > 78 &&
		  !strncmp(eol - 78, "; before cut 0, reached through the jump at dword 22 of the buffer handed over", 78),
		  text);
	/* an indirect tessellated draw, the run's fourth: not read at walk time, read at the stop */
	g_tl_indirect = TL_IND_AFTER;
	rc = tess_list_child(TL_FENCE, 0, TL_NOJUMP, 0, 0, &base, text, sizeof text);
	char now[512];
	snprintf(now, sizeof now, "graphics queue buffer #1: tessellated draw 3 at dword 26 (0xc0083800): ");
	l = strstr(text, now);
	eol = l ? strchr(l, '\n') : NULL;
	snprintf(now, sizeof now, "; at walk time: not read (the run's first tessellated draw only); now: count 3, arguments "
		 "36 2 6 -3 1; after the last cut\n");
	check_log("tess dump: a later indirect tessellated draw is not read at walk time, only at the stop",
		  rc == 7 && l && eol && strstr(l, now) && strstr(l, now) < eol, text);
	/* the run's first, alone in its buffer: read at walk time (count 3) and again at the stop, after
	 * the "GPU" wrote count 2 when the job was handed to it (f_submit): "now" is the stop's read */
	g_tl_indirect = TL_IND_ALONE;
	g_submit_poke = g_arena + TL_COUNT, g_submit_poke_value = 2;
	rc = tess_list_child(TL_FENCE, 0, TL_NOJUMP, 0, 0, &base, text, sizeof text);
	g_submit_poke = NULL;
	snprintf(now, sizeof now, "graphics queue buffer #1: tessellated draw 0 at dword 8 (0xc0083800): ");
	l = strstr(text, now);
	eol = l ? strchr(l, '\n') : NULL;
	snprintf(now, sizeof now, "VGT_TESS_DISTRIBUTION not written, indirect multi: base %#" PRIx64 " offset 0x10 control "
		 "0x40000000 count 4 (read from memory at %#" PRIx64 ") stride 20, first arguments at %#" PRIx64 "; at walk "
		 "time: count 3, arguments 36 2 6 -3 1; now: count 2, arguments 36 2 6 -3 1; after the last cut\n",
		 (uint64_t)(uintptr_t)(g_arena + TL_ARGS), (uint64_t)(uintptr_t)(g_arena + TL_COUNT),
		 (uint64_t)(uintptr_t)(g_arena + TL_ARGS) + 0x10u);
	check_log("tess dump state: at the stop, an indirect tessellated draw's count and arguments read now (count 2 "
		  "written after the walk's 3)", rc == 7 && l && eol && strstr(l, now) && strstr(l, now) < eol, text);
	/* its arguments, then its count, at an address in no mapping (below vm.mmap_min_addr, which no
	 * mmap without MAP_FIXED takes; mincore answers ENOMEM there: linux v6.18 mm/mincore.c:240-242,
	 * do_mincore's vma_lookup, and 308-317, the loop that stops at the first address in no mapping,
	 * so the guard below shows the range [0x1000, 0x3000) is not wholly mapped, not that each of
	 * its pages is in no mapping; below vm.mmap_min_addr both are), which the walk
	 * takes as GPU-visible (g_gone_lo/hi: memory unmapped after the GPU's record): each read says
	 * "unreadable", walk time and stop, no fault. AGC_PEEK_MUTATION 1 (a direct read) dies in the
	 * child: both "peek:" checks fail (test_agc_submit_m17) */
	static const struct { uint64_t base, count; const char *read, *what; } k_gone[2] = {
		{ 0x1000u, 0, "count 3, arguments unreadable",
		  "peek: a stopped indirect draw's arguments in no mapping read \"arguments unreadable\", no fault" },
		{ 0, 0x2000u, "count unreadable, arguments 36 2 6 -3 1",
		  "peek: a stopped indirect draw's count in no mapping reads \"count unreadable\", no fault" },
	};
	unsigned char vec[2];
	const bool unmapped = mincore((void *)(uintptr_t)0x1000u, 2 * 4096, vec) == -1 && errno == ENOMEM;
	for (unsigned k = 0; k < 2; k++) {
		g_tl_base = k_gone[k].base, g_tl_count_va = k_gone[k].count;
		g_gone_lo = 0x1000u, g_gone_hi = 0x3000u;   /* the walk's GPU-visibility check passes there */
		rc = tess_list_child(TL_FENCE, 0, TL_NOJUMP, 0, 0, &base, text, sizeof text);
		g_tl_base = g_tl_count_va = 0;
		g_gone_lo = g_gone_hi = 0;
		snprintf(now, sizeof now, "graphics queue buffer #1: tessellated draw 0 at dword 8 (0xc0083800): ");
		l = strstr(text, now);
		eol = l ? strchr(l, '\n') : NULL;
		snprintf(now, sizeof now, "; at walk time: %s; now: %s; after the last cut\n", k_gone[k].read, k_gone[k].read);
		check_log(k_gone[k].what, unmapped && rc == 7 && l && eol && strstr(l, now) && strstr(l, now) < eol, text);
	}
	g_tl_indirect = TL_IND_NONE;
	printf("[agcsubmit] tess jumps: a stopped graphics buffer names its jumps and places its draws and cuts\n");
}

/*
 * The first tessellated draw of the run prints, once, the registers its buffer set before it and
 * the four V# at the pointer in the HS stage's user SGPRs 10-11 (libs/agc_submit.c tess_dump;
 * title D's hull shaders read the factor ring's and the off-chip V# there, +0x20 and +0x30). The
 * buffer, walked with a factor ring: SET_CONTEXT_REG VGT_SHADER_STAGES_EN (0x2d5)
 * and VGT_LS_HS_CONFIG; SET_SH_REG SPI_SHADER_USER_DATA_HS_10/11 (SH 0x116, gfx10.json 0xb458) =
 * the table at arena dword TD_TABLE; SET_UCONFIG_REG VGT_INDEX_TYPE (uconfig 0x243) = 1 and GE_CNTL
 * (uconfig 0x25b) = 0x1fe3f; SET_SH_REG SPI_SHADER_PGM_RSRC2_HS (SH 0x10b) = 0x2800a4 (the hull
 * headers' values, research/libSceAgc-tessellation-gfx10-state.md); SET_BASE at arena dword TD_ARGS;
 * a DRAW_INDEX_INDIRECT_MULTI at dword 21 (offset 0x10, count 4 read from memory at TD_COUNT,
 * which holds 3, stride 20) and a DRAW_INDEX_AUTO at 31. The table's four V#, each word 2 (the
 * number of records) unlike its word 3: base, stride and records decoded per mesa gfx10-rsrc.json
 * SQ_BUF_RSRC_WORD0-3. Controls: test_agc_submit_m26 (AGC_TESS_DUMP_MUTATION 1) reads the number
 * of records from word 3: the four "tess dump V#:" checks fail; test_agc_submit_m27
 * (AGC_TESS_DUMP_MUTATION 2) reads the indirect arguments at SET_BASE without the offset: the
 * two "tess dump state:" checks fail (this one at walk time, tess_jump_tests' at the stop).
 */
#define TD_TABLE 3200u                  /* 16-byte aligned */
#define TD_ARGS  3300u
#define TD_COUNT 3400u
static int tess_dump_child(uint32_t stages, char *text, size_t size)
{
	uint32_t *b = g_arena + FS_BUF, n = 0;
	memset(g_arena, 0, sizeof g_arena);
	static const uint32_t k_table[16] = {
		0x00001000u, 0x00000020u, 0x00000100u, 0x31014facu,
		0x00002000u, 0x00000020u, 0x00000200u, 0x31014facu,
		0x015bc000u, 0x00000020u, 0x0003fff8u, 0x31014facu,
		0x42000000u, 0x00100020u, 0x01000000u, 0x31016facu,
	};
	memcpy(g_arena + TD_TABLE, k_table, sizeof k_table);
	uint64_t tv = (uint64_t)(uintptr_t)(g_arena + TD_TABLE);
	b[n++] = 0xc0026900u, b[n++] = 0x2d5u, b[n++] = stages, b[n++] = 0x304u;
	b[n++] = 0xc0027600u, b[n++] = 0x116u, b[n++] = (uint32_t)tv, b[n++] = (uint32_t)(tv >> 32);
	b[n++] = 0xc0017900u, b[n++] = 0x243u, b[n++] = 1u;
	b[n++] = 0xc0017900u, b[n++] = 0x25bu, b[n++] = 0x1fe3fu;
	b[n++] = 0xc0017600u, b[n++] = 0x10bu, b[n++] = 0x2800a4u;
	/* the arguments: a wrong pair at SET_BASE itself, the draw's 0x10 bytes further */
	static const uint32_t k_args[9] = { 99, 99, 99, 99, 36, 2, 6, 0xfffffffdu, 1 };
	memcpy(g_arena + TD_ARGS, k_args, sizeof k_args);
	g_arena[TD_COUNT] = 3;
	uint64_t av = (uint64_t)(uintptr_t)(g_arena + TD_ARGS), cv = (uint64_t)(uintptr_t)(g_arena + TD_COUNT);
	b[n++] = 0xc0021100u, b[n++] = 1u, b[n++] = (uint32_t)av, b[n++] = (uint32_t)(av >> 32);
	/* dword 21: DRAW_INDEX_INDIRECT_MULTI (agc_cb.c draw_indirect_multi's layout), COUNT_INDIRECT_ENABLE */
	b[n++] = 0xc0083800u, b[n++] = 0x10u, b[n++] = 0, b[n++] = 0, b[n++] = 1u << 30, b[n++] = 4u;
	b[n++] = (uint32_t)cv, b[n++] = (uint32_t)(cv >> 32), b[n++] = 20u, b[n++] = 0;
	b[n++] = 0xc0012d00u, b[n++] = 3, b[n++] = 2;                       /* dword 31 */
	char out[] = "/tmp/test_agc_submit_tdump_XXXXXX";
	int fd = mkstemp(out);
	if (fd < 0)
		return -2;
	close(fd);
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		g_tf_ring = (uint64_t)(uintptr_t)(g_arena + 3000);
		if (!freopen(out, "w", stdout))
			_exit(3);
		unsigned packets, flips;
		ariel_agc_submit_check(b, n, &packets, &flips);
		fflush(stdout);
		_exit(10 + (int)ariel_agc_submit_tess_draws());
	}
	int st = 0;
	waitpid(p, &st, 0);
	FILE *f = fopen(out, "r");
	size_t got = f ? fread(text, 1, size - 1, f) : 0;
	text[got] = 0;
	if (f)
		fclose(f);
	unlink(out);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static unsigned count_of(const char *s, const char *what);

/*
 * The GFX10 VERT_GRP_SIZE rule's warning (libs/agc_submit.c vert_grp_check;
 * sdk/PROPOSAL-ge-cntl-vert-grp.md, 1A): a hand-made buffer that loads GE_CNTL (uconfig 0x25b) with
 * LOAD_UCONFIG_REG_INDEX from a pair in its memory, as title F does, sets VGT_GS_ONCHIP_CNTL
 * (context 0x291) = 0x10020040 (ES_VERTS_PER_SUBGRP 64, gfx10.json bits 0-10) unless `onchip` is 0,
 * and draws twice with DRAW_INDEX_AUTO, no HS_EN. The child exits with 10 + the draws counted as
 * breaking the rule; its output is returned in `text`.
 */
#define VG_PAIRS 3600u
unsigned ariel_agc_submit_vert_grp_broken(void);

static int vert_grp_child(uint32_t ge_cntl, uint32_t onchip, char *text, size_t size)
{
	uint32_t *b = g_arena + FS_BUF, n = 0;
	memset(g_arena, 0, sizeof g_arena);
	struct pair *uc = (struct pair *)(void *)(g_arena + VG_PAIRS);
	uc[0] = (struct pair){ 0x25b, ge_cntl };
	if (onchip)
		b[n++] = 0xc0016900u, b[n++] = 0x291u, b[n++] = onchip;         /* SET_CONTEXT_REG */
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = b + n;
	c.top = c.cursor_down = b + n + 64;
	sceAgcDcbSetUcRegistersIndirect(&c, uc, 1);
	n = (uint32_t)(c.cursor_up - b);
	for (unsigned k = 0; k < 2; k++)
		b[n++] = 0xc0012d00u, b[n++] = 0x3a98u, b[n++] = 2;              /* DRAW_INDEX_AUTO */
	char out[] = "/tmp/test_agc_submit_vg_XXXXXX";
	int fd = mkstemp(out);
	if (fd < 0)
		return -2;
	close(fd);
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		if (!freopen(out, "w", stdout))
			_exit(3);
		unsigned packets, flips;
		ariel_agc_submit_check(b, n, &packets, &flips);
		fflush(stdout);
		_exit(10 + (int)ariel_agc_submit_vert_grp_broken());
	}
	int st = 0;
	waitpid(p, &st, 0);
	FILE *f = fopen(out, "r");
	size_t got = f ? fread(text, 1, size - 1, f) : 0;
	text[got] = 0;
	if (f)
		fclose(f);
	unlink(out);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void vert_grp_tests(void)
{
	static char text[8192];
	static const char line[] = "[agc] a draw's GE_CNTL 0x8040 (VERT_GRP_SIZE 64) breaks the GFX10 VERT_GRP_SIZE rule "
				   "with VGT_GS_ONCHIP_CNTL 0x10020040 (ES_VERTS_PER_SUBGRP 64, wants at most 59)";
	int rc = vert_grp_child(0x8040, 0x10020040, text, sizeof text);
	check_log("vert grp walk: title F's 0x8040 loaded, two non-tessellated draws: both counted, the line printed once",
		  rc == 12 && count_of(text, line) == 1 && count_of(text, "breaks the GFX10 VERT_GRP_SIZE rule") == 1, text);
	rc = vert_grp_child(0x7640, 0x10020040, text, sizeof text);
	check_log("vert grp walk: 0x7640 (the rule's value): none counted, no line",
		  rc == 10 && count_of(text, "breaks the GFX10 VERT_GRP_SIZE rule") == 0, text);
	rc = vert_grp_child(0x8040, 0, text, sizeof text);
	check_log("vert grp walk: 0x8040 without VGT_GS_ONCHIP_CNTL in the buffer: not judged",
		  rc == 10 && count_of(text, "breaks the GFX10 VERT_GRP_SIZE rule") == 0, text);
	printf("[agcsubmit] vert grp walk: a draw breaking the GFX10 VERT_GRP_SIZE rule is printed once, the rule's "
	       "value is not\n");
}

static void tess_dump_tests(void)
{
	static char text[32768];
	static const char *const k_vsharp[4] = {
		"table +0x00 V# 00001000 00000020 00000100 31014fac: base 0x2000001000 stride 0 num_records 0x100, dst_sel "
		"0xfac format 20 index_stride 0 add_tid 0 oob_select 3 type 0 swizzle 0\n",
		"table +0x10 V# 00002000 00000020 00000200 31014fac: base 0x2000002000 stride 0 num_records 0x200, dst_sel "
		"0xfac format 20 index_stride 0 add_tid 0 oob_select 3 type 0 swizzle 0\n",
		"table +0x20 V# 015bc000 00000020 0003fff8 31014fac: base 0x20015bc000 stride 0 num_records 0x3fff8, dst_sel "
		"0xfac format 20 index_stride 0 add_tid 0 oob_select 3 type 0 swizzle 0\n",
		"table +0x30 V# 42000000 00100020 01000000 31016fac: base 0x2042000000 stride 16 num_records 0x1000000, "
		"dst_sel 0xfac format 22 index_stride 0 add_tid 0 oob_select 3 type 0 swizzle 0\n",
	};
	const uint32_t tess = 0x1u | 1u << 2 | 2u << 3, flat = 0x1u | 2u << 3;
	char want[192], what[128];
	const char *l, *eol;
	int rc = tess_dump_child(tess, text, sizeof text);
	check_log("tess dump: the run's first tessellated draw (dword 21) is dumped once, not the second",
		  rc == 12 && count_of(text, "[agcdriver] first tessellated draw (0) at dword 21 (0xc0083800): the registers "
				     "this buffer set before it") == 1 && count_of(text, "first tessellated draw (") == 1, text);
	char state[512];
	snprintf(state, sizeof state, "VGT_TF_PARAM not written, factor ring %#" PRIx64 " 0x3fff8 bytes, GE_CNTL 0x1fe3f, "
		 "RSRC2_HS 0x2800a4, RSRC3_HS not written, VGT_GS_ONCHIP_CNTL not written, VGT_PRIMITIVEID_EN not written, "
		 "VGT_TESS_DISTRIBUTION not written, indirect multi: base %#" PRIx64 " offset 0x10 control 0x40000000 count "
		 "4 (read from memory at %#" PRIx64 ") stride 20, first arguments at %#" PRIx64 "; at walk time: count 3, "
		 "arguments 36 2 6 -3 1\n",
		 (uint64_t)(uintptr_t)(g_arena + 3000), (uint64_t)(uintptr_t)(g_arena + TD_ARGS),
		 (uint64_t)(uintptr_t)(g_arena + TD_COUNT), (uint64_t)(uintptr_t)(g_arena + TD_ARGS) + 0x10u);
	l = strstr(text, "[agcdriver] first tessellated draw: state: stages 0x15, ");
	eol = l ? strchr(l, '\n') : NULL;
	check_log("tess dump state: the ranked registers and the indirect draw's count and arguments read at walk time",
		  l && eol && strstr(l, state) && strstr(l, state) < eol + 1, text);
	check_log("tess dump: the context registers with their addresses and values",
		  strstr(text, "[agcdriver] first tessellated draw: context registers written before it: 2\n"
			       "[agcdriver] first tessellated draw: context 0x28b54=0x15 0x28b58=0x304\n") != NULL, text);
	check_log("tess dump: the uconfig register kept with its value",
		  strstr(text, "[agcdriver] first tessellated draw: uconfig 0x3090c=0x1 0x3096c=0x1fe3f\n") != NULL, text);
	snprintf(want, sizeof want, " 9=- 10=%#x 11=%#x 12=- ", (uint32_t)(uintptr_t)(g_arena + TD_TABLE),
		 (uint32_t)((uint64_t)(uintptr_t)(g_arena + TD_TABLE) >> 32));
	l = strstr(text, "[agcdriver] first tessellated draw: HS user SGPRs 0-31 (SH 0xb430..): 0=- ");
	eol = l ? strchr(l, '\n') : NULL;
	check_log("tess dump: the HS stage's user SGPRs, 10-11 the table's pointer",
		  l && eol && strstr(l, want) && strstr(l, want) < eol, text);
	snprintf(want, sizeof want, "[agcdriver] first tessellated draw: the table at %#" PRIx64 " (HS user SGPRs 10-11)",
		 (uint64_t)(uintptr_t)(g_arena + TD_TABLE));
	check_log("tess dump: the table named at the HS user SGPRs' pointer", strstr(text, want) != NULL, text);
	for (unsigned k = 0; k < 4; k++) {
		snprintf(what, sizeof what, "tess dump V#: the table's V# %u decoded (base, stride, num_records)", k);
		check_log(what, strstr(text, k_vsharp[k]) != NULL, text);
	}
	rc = tess_dump_child(flat, text, sizeof text);
	check_log("tess dump control: the same buffer without HS_EN dumps nothing",
		  rc == 10 && !strstr(text, "first tessellated draw"), text);
	printf("[agcsubmit] tess dump: the run's first tessellated draw prints its registers and the HS table's V#\n");
}

/*
 * The "[gpu-alloc]" line (libs/gpu_alloc_log.h): VA range, size, domain and purpose. Control:
 * test_agc_submit_m19 (ARIEL_GPU_ALLOC_LOG_MUTATION 1) leaves the size out; both line checks fail.
 */
static void alloc_log_tests(void)
{
	char line[512];
	ariel_gpu_alloc_format(line, sizeof line, true, 0x10c691000ull, 0x9000u, "GTT", "a test pool");
	check_log("gpu-alloc: a BO's line carries its range, size, domain and purpose",
		  !strcmp(line, "[gpu-alloc] made [0x10c691000, 0x10c69a000) 0x9000 bytes GTT: a test pool\n"), line);
	ariel_gpu_alloc_format(line, sizeof line, true, 0, 0x10000u, "GDS", "a test GDS");
	check_log("gpu-alloc: a BO with no GPU address says so, with its size",
		  !strcmp(line, "[gpu-alloc] made (no GPU address) 0x10000 bytes GDS: a test GDS\n"), line);
	ariel_gpu_alloc_format(line, sizeof line, false, 0x10c691000ull, 0x9000u, "GTT", "a test pool");
	check_log("gpu-alloc control: the free line starts with freed",
		  !strncmp(line, "[gpu-alloc] freed [0x10c691000, ", 32), line);
	/* a BO in the system's own VM: fixed words before its range, so a grep for a title VM address
	 * ("made [0x...") does not match it */
	ariel_gpu_alloc_format_in(line, sizeof line, true, true, 0x10c691000ull, 0x1000u, "GTT", "a test IB");
	check_log("gpu-alloc vm: a BO of the system's own VM is marked, a title VM grep misses it",
		  !strncmp(line, "[gpu-alloc] made in the system's own VM [0x10c691000, 0x10c692000) ", 67) &&
		  !strstr(line, "made [0x"), line);
}

/*
 * The waits carried on the CPU (libs/agc_submit.c "The waits carried on the CPU";
 * sdk/PROPOSAL-compute-queue/amendment-2.md amendment 2: W-A, W2-a, W3, W4-a). The buffers are title
 * D's shape: a buffer that opens with a 64-bit WAIT_REG_MEM between its two thread-trace tags,
 * function 5 (greater or equal), reference 1, on label L, then its own fence (two releases of one
 * value into two labels); the graphics buffer that releases L. Title C's shape: build_acb's four
 * waits, each followed by a COPY_DATA of the GPU clock. The fake GPU writes no memory unless
 * g_fake_writes (then a graphics IB's RELEASE_MEMs of a value are written at its submission).
 */
#define HW_LABEL (ACB_DATA + 64u)       /* L: 2 dwords; the label released with it at + 4 dwords */

/* title D's compute buffer at slot 0 (state: a SET_SH_REG before the wait); its length */
static uint32_t hw_acb(bool state)
{
	uint32_t *b = g_arena + ACB_AT;
	memset(b, 0, 200 * 4);
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = b;
	c.top = c.cursor_down = b + 200;
	static const uint32_t sh[2];
	if (state)
		sceAgcCbSetShRegisterRangeDirect(&c, 0x240, sh, 2);
	sceAgcAcbWaitRegMem(&c, 1, 5, 0, g_arena + HW_LABEL, 1, ~0ull, 400);
	sceAgcCbNop(&c, 4);
	sceAgcCbReleaseMem(&c, 0x28, 0, 1, 3, g_arena + HW_LABEL + 8, 2, 7, 0, 1, 0, 0);
	sceAgcCbReleaseMem(&c, 0x28, 0, 1, 0, g_arena + HW_LABEL + 12, 2, 7, 0, 1, 0, 0);
	return (uint32_t)(c.cursor_up - b);
}

/* the graphics buffer at slot 1: wait false: it releases `value` to L and to the label beside it;
 * wait true: it opens with the wait on L instead; its length */
static uint32_t hw_dcb(bool wait, uint64_t value)
{
	uint32_t *b = g_arena + ACB_AT + 200;
	memset(b, 0, 200 * 4);
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = b;
	c.top = c.cursor_down = b + 200;
	if (wait) {
		sceAgcDcbWaitRegMem(&c, 1, 5, 0, 0, g_arena + HW_LABEL, 1, ~0ull, 400);
		sceAgcCbNop(&c, 4);
	} else {
		sceAgcCbNop(&c, 4);
		sceAgcCbReleaseMem(&c, 0x28, 0, 1, 3, g_arena + HW_LABEL + 4, 2, value, 0, 1, 0, 0);
		sceAgcCbReleaseMem(&c, 0x28, 0, 1, 0, g_arena + HW_LABEL, 2, value, 0, 1, 0, 0);
	}
	return (uint32_t)(c.cursor_up - b);
}

/* a buffer at slot 0 that opens with one wait of `wide` form, function `func` (7 patched in: the
 * writer refuses it), reference and mask, on L, then a NOP; its length */
static uint32_t fn_acb(bool wide, unsigned func, uint64_t ref, uint64_t mask)
{
	uint32_t *b = g_arena + ACB_AT;
	memset(b, 0, 200 * 4);
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = b;
	c.top = c.cursor_down = b + 200;
	uint32_t *w = sceAgcAcbWaitRegMem(&c, wide, func == 7u ? 3u : (uint8_t)func, 0, g_arena + HW_LABEL, ref, mask, 400);
	if (func == 7u)
		w[5] |= 7u;                     /* dword 1 of the wait, after the 4-dword tag */
	sceAgcCbNop(&c, 4);
	return (uint32_t)(c.cursor_up - b);
}

/* the fake GPU's log of a buffer at arena dword `at` (dw dwords) on queue q (0 graphics) with each
 * wait on memory carried on the CPU: one submission per part, the wait packets left out; `mark` and
 * `event` end the last part (its interrupt release) */
static void parts_log(char *out, size_t size, uint32_t q, uint32_t at, uint32_t dw, const char *mark, const char *event)
{
	const uint32_t *b = g_arena + at;
	uint32_t from = 0;
	int l = 0;
	out[0] = 0;
	for (uint32_t i = 0; i < dw;) {
		uint32_t n = ((b[i] >> 16) & 0x3fffu) + 2u, op = (b[i] >> 8) & 0xffu;
		if (op == 0x3cu || op == 0x93u) {
			if (i > from && q)
				l += snprintf(out + l, size - l, "S%u: P R%u+%u | W%u ", q, at + from, i - from, q);
			else if (i > from)
				l += snprintf(out + l, size - l, "P R%u+%u | W42 ", at + from, i - from);
			from = i + n;
		}
		i += n;
	}
	if (q)
		snprintf(out + l, size - l, "S%u: P R%u+%u%s | %sW%u ", q, at + from, dw - from, mark, event, q);
	else
		snprintf(out + l, size - l, "P R%u+%u%s | %sW42 E0 ", at + from, dw - from, mark, event);
}

/*
 * One case in a child: the buffer at arena dword `at` on queue q (0 graphics), L set to init (its
 * width: wide) before the hand-over. The child looks at the log after mid_ms (g_mid); with names,
 * asks ariel_agc_submit_names there and after the drain (g_cq_hold[WA_NM_*]); with report, prints the queues' report there and at the end; with cross, hands over title
 * D's graphics buffer releasing cross_value and looks again 100 ms later (g_mid2); waits extra_ms;
 * writes `release` to L; drains. Its exit status; its output in g_wa_said.
 */
enum { WA_NM_LABEL = 128, WA_NM_AT, WA_NM_ABOVE, WA_NM_BELOW, WA_NM_RING, WA_NM_LABEL_AFTER, WA_NM_RING_AFTER,
       NM2_L1, NM2_L2, NM2_PASSED, NM2_L1_PAST, NM2_L2_PAST, NM2_L1_AFTER, NM2_L2_AFTER, WA_NM_END, WB_PASSED };
struct wa_case {
	uint32_t q, at, dw;
	bool wide, cut_off, twice, names, report, cross;
	uint64_t init, release, cross_value;
	int mid_ms, extra_ms;
	int first_ms, again_ms;         /* > 0: the W4-a lines' times, shortened */
};
static char g_wa_said[16384];
static char *g_mid2;

static void label_set(bool wide, uint64_t v)
{
	if (wide)
		*(volatile uint64_t *)(void *)(g_arena + HW_LABEL) = v;
	else
		*(volatile uint32_t *)(void *)(g_arena + HW_LABEL) = (uint32_t)v;
}

static int wa_child(const struct wa_case *k)
{
	uint32_t gdw = k->cross ? hw_dcb(false, k->cross_value) : 0;
	memset(g_arena + HW_LABEL, 0, 16 * 4);
	label_set(true, 0);
	if (!k->wide)
		g_arena[HW_LABEL + 1] = 1;      /* beside a 32-bit label: an 8-byte read would see it */
	label_set(k->wide, k->init);
	g_log[0] = 0;
	g_mid2[0] = 0;
	memset(g_labels, 0, sizeof g_labels);
	g_wait_rc = 0;
	g_lost_mark = -1;
	for (unsigned q = 0; q < AGC_CQ_END; q++)
		g_cq_hold[q] = 0;
	for (unsigned i = WA_NM_LABEL; i < WA_NM_END; i++)
		g_cq_hold[i] = -1;
	g_fake_writes = k->cross;
	char *mid = (char *)g_cq_hold + 1024;
	mid[0] = 0;
	char out[] = "/tmp/test_agc_submit_wa_XXXXXX";
	int fd = mkstemp(out);
	if (fd < 0)
		return 99;
	close(fd);
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		freopen(out, "w", stdout);
		alarm(10);              /* a wait the code under test never releases fails the case, not the run */
		if (k->cut_off)
			ariel_agc_submit_cut_waits(false);
		if (k->first_ms > 0)
			ariel_agc_submit_hold_lines((uint64_t)k->first_ms * 1000000ull, (uint64_t)k->again_ms * 1000000ull);
		struct agc_submit_packet pk = { g_arena + k->at, k->dw, 0, { 0 } };
		struct agc_submit_packet kg = { g_arena + ACB_AT + 200, gdw, 0, { 0 } };
		for (int n = 0; n < (k->twice ? 2 : 1); n++) {
			if (k->q)
				sceAgcDriverSubmitAcb(k->q, &pk);
			else
				sceAgcDriverSubmitDcb(&pk);
		}
		struct timespec ts = { 0, (long)k->mid_ms * 1000000L };
		nanosleep(&ts, NULL);
		pthread_mutex_lock(&g_loglock);
		snprintf(mid, 3000, "%s", g_log);
		pthread_mutex_unlock(&g_loglock);
		const uint64_t lv = (uint64_t)(uintptr_t)(g_arena + HW_LABEL), lw = k->wide ? 8u : 4u;
		uint64_t at = 0;
		if (k->names) {
			/* what an unmap asks under the memory lock (B1): the label, the ranges right above
			 * and below it, then the factor ring set now (its own range, away from the label) */
			g_cq_hold[WA_NM_LABEL] = ariel_agc_submit_names(lv, lw, &at);
			g_cq_hold[WA_NM_AT] = at == lv;
			g_cq_hold[WA_NM_ABOVE] = ariel_agc_submit_names(lv + lw, 64, &at);
			g_cq_hold[WA_NM_BELOW] = ariel_agc_submit_names(lv - 64, 64, &at);
			g_tf_ring = (uint64_t)(uintptr_t)(g_arena + 3000);
			g_cq_hold[WA_NM_RING] = ariel_agc_submit_names(g_tf_ring + 0x100, 0x100, &at);
		}
		if (k->report) {
			ariel_agc_submit_report_queues();
			ariel_agc_submit_report_pending();
		}
		if (k->cross) {
			sceAgcDriverSubmitDcb(&kg);
			struct timespec t2 = { 0, 100000000L };
			nanosleep(&t2, NULL);
			pthread_mutex_lock(&g_loglock);
			snprintf(g_mid2, 3000, "%s", g_log);
			pthread_mutex_unlock(&g_loglock);
		}
		struct timespec te = { k->extra_ms / 1000, (long)(k->extra_ms % 1000) * 1000000L };
		nanosleep(&te, NULL);
		label_set(k->wide, k->release);
		ariel_agc_submit_drain();
		if (k->names) {
			g_cq_hold[WA_NM_LABEL_AFTER] = ariel_agc_submit_names(lv, lw, &at);
			g_cq_hold[WA_NM_RING_AFTER] = ariel_agc_submit_names(g_tf_ring + 0x100, 0x100, &at);
		}
		if (k->report) {
			ariel_agc_submit_report_queues();
			ariel_agc_submit_report_pending();
		}
		fflush(stdout);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	g_fake_writes = false;
	snprintf(g_mid, sizeof g_mid, "%s", mid);
	FILE *f = fopen(out, "r");
	size_t got = f ? fread(g_wa_said, 1, sizeof g_wa_said - 1, f) : 0;
	g_wa_said[got] = 0;
	if (f)
		fclose(f);
	unlink(out);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static unsigned count_of(const char *s, const char *what)
{
	unsigned n = 0;
	for (; (s = strstr(s, what)); s++)
		n++;
	return n;
}

/*
 * The names past the head and behind it (B1: ariel_agc_submit_names reads next_hold and every
 * queued buffer). Two 64-bit labels: L1 (HW_LABEL) and L2 (NM2_LABEL2: HW_LABEL + 16 dwords), both 0 at the
 * hand-over; each wait function 5 (greater or equal), reference 1. behind false: one buffer on
 * queue 0x20 at slot 0 with a wait on L1, a NOP, a wait on L2, a NOP: names asked while it holds at
 * the first wait, then L1 written 1 and names asked once the part between the waits reached the
 * GPU (the first wait passed: next_hold 1). behind true: the buffer at slot 0 holds at its wait on
 * L1, a second buffer at slot 1 queued behind it on the same queue waits on L2: names asked with
 * both queued. Both: L1 and L2 written 1, drained, names asked again. Results in g_cq_hold[NM2_*].
 */
#define NM2_LABEL2 (HW_LABEL + 16u)
static void nm2_wait(struct cb *c, uint32_t label)
{
	sceAgcAcbWaitRegMem(c, 1, 5, 0, g_arena + label, 1, ~0ull, 400);
	sceAgcCbNop(c, 4);
}
static uint32_t nm2_buffer(uint32_t at, bool two)
{
	uint32_t *b = g_arena + at;
	memset(b, 0, 200 * 4);
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = b;
	c.top = c.cursor_down = b + 200;
	nm2_wait(&c, at == ACB_AT ? HW_LABEL : NM2_LABEL2);
	if (two)
		nm2_wait(&c, NM2_LABEL2);
	return (uint32_t)(c.cursor_up - b);
}
static int nm2_child(bool behind)
{
	const uint32_t d0 = nm2_buffer(ACB_AT, !behind), d1 = behind ? nm2_buffer(ACB_AT + 200, false) : 0;
	volatile uint64_t *l1 = (volatile uint64_t *)(void *)(g_arena + HW_LABEL);
	volatile uint64_t *l2 = (volatile uint64_t *)(void *)(g_arena + NM2_LABEL2);
	*l1 = 0, *l2 = 0;
	g_log[0] = 0;
	g_wait_rc = 0;
	for (unsigned q = 0; q < AGC_CQ_END; q++)
		g_cq_hold[q] = 0;
	for (unsigned i = WA_NM_LABEL; i < WA_NM_END; i++)
		g_cq_hold[i] = -1;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		freopen("/dev/null", "w", stdout);
		alarm(10);
		const uint64_t v1 = (uint64_t)(uintptr_t)l1, v2 = (uint64_t)(uintptr_t)l2;
		uint64_t at = 0;
		struct agc_submit_packet k0 = { g_arena + ACB_AT, d0, 0, { 0 } };
		struct agc_submit_packet k1 = { g_arena + ACB_AT + 200, d1, 0, { 0 } };
		sceAgcDriverSubmitAcb(0x20, &k0);
		if (behind)
			sceAgcDriverSubmitAcb(0x20, &k1);
		struct timespec ts = { 0, 100000000L };
		nanosleep(&ts, NULL);
		g_cq_hold[NM2_L1] = ariel_agc_submit_names(v1, 8, &at);
		g_cq_hold[NM2_L2] = ariel_agc_submit_names(v2, 8, &at);
		if (!behind) {
			*l1 = 1;
			/* the first wait passed once the part between the waits reached the GPU */
			int n = 0, jobs = 0;
			for (; n < 2000 && jobs < 2; n++) {
				struct timespec t1 = { 0, 1000000L };
				nanosleep(&t1, NULL);
				pthread_mutex_lock(&g_loglock);
				jobs = (int)count_of(g_log, "S32:");
				pthread_mutex_unlock(&g_loglock);
			}
			g_cq_hold[NM2_PASSED] = jobs == 2;
			nanosleep(&ts, NULL);
			g_cq_hold[NM2_L1_PAST] = ariel_agc_submit_names(v1, 8, &at);
			g_cq_hold[NM2_L2_PAST] = ariel_agc_submit_names(v2, 8, &at);
		}
		*l1 = 1, *l2 = 1;
		ariel_agc_submit_drain();
		g_cq_hold[NM2_L1_AFTER] = ariel_agc_submit_names(v1, 8, &at);
		g_cq_hold[NM2_L2_AFTER] = ariel_agc_submit_names(v2, 8, &at);
		fflush(stdout);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void wa_tests(void)
{
	char want[1024], first[128], line[320];
	const uint32_t adw = hw_acb(false);
	struct wa_case k;

	/* title D's shape across queues (the order of run ao2q): the compute buffer on 0x21 first, the
	 * graphics buffer that releases L with 1 100 ms later; the fake GPU writes the release. The
	 * first job is the opening tag alone, nothing past the wait while L reads 0; the rest once the
	 * graphics buffer's release is written. */
	snprintf(first, sizeof first, "S33: P R%u+4 | W33 ", ACB_AT);
	k = (struct wa_case){ .q = 0x21, .at = ACB_AT, .dw = adw, .wide = true, .cross = true, .cross_value = 1,
			      .init = 0, .release = 1, .mid_ms = 100 };
	expect("W-A: title D's shape, its wait on another queue's label, is carried out", wa_child(&k), 0);
	check_log("W-A: title D's shape: before the release only the part before the wait is on the GPU",
		  !strcmp(g_mid, first), g_mid);
	parts_log(want, sizeof want, 0x21, ACB_AT, adw, "", "");
	const char *rel = strstr(g_log, "P R3500+"), *second = strstr(g_log + strlen(first), "S33:");
	check_log("W-A: title D's shape: the part after the wait reaches the GPU after the releasing buffer",
		  rel && second && rel < second && strstr(g_mid2, "S33: P R3313+"), g_log);
	snprintf(line, sizeof line, "S33: P R%u+%u | W33 ", ACB_AT + 13u, adw - 13u);
	check_log("W-A: title D's shape: two jobs, the wait packet left out (dwords 4-12)",
		  !strncmp(g_log, first, strlen(first)) && strstr(g_log, line) && count_of(g_log, "S33:") == 2, g_log);
	check_log("W-A: the parts' log as the walk's model gives it", strstr(want, line) != NULL, want);
	/* control: the release of a value that does not meet the wait (0 for >= 1): nothing past the wait */
	k.cross_value = 0;
	expect("W-A control: a label released with a value that does not meet the wait", wa_child(&k), 0);
	check_log("W-A control: the part after the wait is not submitted while the label holds another value",
		  count_of(g_mid2, "S33:") == 1 && strstr(g_mid2, "P R3500+"), g_mid2);

	/* the cut off (the tests' control): today's single job of the whole buffer at once, though L
	 * reads 0 */
	k = (struct wa_case){ .q = 0x20, .at = ACB_AT, .dw = adw, .wide = true, .cut_off = true, .init = 0, .release = 1,
			      .mid_ms = 100 };
	snprintf(line, sizeof line, "S32: P R%u+%u | W32 ", ACB_AT, adw);
	expect("W-A control: the cut off, the buffer is carried out", wa_child(&k), 0);
	check_log("W-A control: the cut off gives the single job of the whole buffer, at once", !strcmp(g_mid, line) &&
		  !strcmp(g_log, line), g_log);

	/* title C's shape: four waits, label already 1: five jobs in order, each wait left out, the
	 * interrupt release's mark (cut 4, after the four cuts of the waits; slot 0, the first of its
	 * part) and event in the last one */
	g_arena[ACB_DATA] = 0;
	const uint32_t cdw = build_acb(0, 0x11, 0);
	char cwant[1024];
	parts_log(cwant, sizeof cwant, 0x20, ACB_AT, cdw, " M0", "I32,0x11 ");
	/* its label (ACB_DATA) at 1 before the hand-over: every wait holds when first read */
	g_arena[ACB_DATA] = 1;
	k = (struct wa_case){ .q = 0x20, .at = ACB_AT, .dw = cdw, .wide = true, .init = 0, .release = 0, .mid_ms = 50 };
	expect("W-A: title C's shape is carried out", wa_child(&k), 0);
	check_log("W-A: title C's shape: five jobs in the buffer's order, the waits left out", !strcmp(g_log, cwant), g_log);
	g_arena[ACB_DATA] = 0;

	/* nothing past a wait that does not hold: title C's shape with its four waits moved to L (each
	 * wait's address patched), L at 0, then written 1 */
	{
		uint32_t *b = g_arena + ACB_AT;
		for (uint32_t i = 0; i < cdw;) {
			uint32_t n = ((b[i] >> 16) & 0x3fffu) + 2u, op = (b[i] >> 8) & 0xffu;
			if (op == 0x3cu) {
				b[i + 2] = (uint32_t)arena_at(HW_LABEL);
				b[i + 3] = (uint32_t)(arena_at(HW_LABEL) >> 32);
			}
			i += n;
		}
	}
	k = (struct wa_case){ .q = 0x20, .at = ACB_AT, .dw = cdw, .wide = false, .init = 0, .release = 1, .mid_ms = 100 };
	snprintf(first, sizeof first, "S32: P R%u+4 | W32 ", ACB_AT);
	expect("W-A: title C's shape with its label at 0, written 1 later, is carried out", wa_child(&k), 0);
	check_log("W-A: nothing is submitted past a wait that does not hold", !strcmp(g_mid, first), g_mid);
	check_log("W-A: once the label holds, the five jobs of the buffer's order", !strcmp(g_log, cwant), g_log);

	/* a wait after state stays in its job (W2-a): the whole buffer at once though L reads 0, the
	 * kind named once for two buffers and counted twice in the report. Control: the same buffer
	 * without the SET_SH_REG is cut (the case above) */
	const uint32_t sdw = hw_acb(true);
	k = (struct wa_case){ .q = 0x20, .at = ACB_AT, .dw = sdw, .wide = true, .twice = true, .report = true, .init = 0,
			      .release = 0, .mid_ms = 100 };
	snprintf(line, sizeof line, "S32: P R%u+%u | W32 S32: P R%u+%u | W32 ", ACB_AT, sdw, ACB_AT, sdw);
	expect("W-A: two buffers with a wait after state are carried out", wa_child(&k), 0);
	check_log("W-A: a wait after state is left in its job: one job per buffer, at once", !strcmp(g_mid, line), g_mid);
	check_log("W-A: the kind of a wait left on the GPU is named once",
		  count_of(g_wa_said, "a wait on memory after the buffer's first packet that sets or uses register state") ==
		  1, g_wa_said);
	check_log("W-A: and counted in the report", strstr(g_wa_said, "carried out on the CPU (amendment 2, W-A): 0, 0 of "
		  "them held (not holding when first read); left on the GPU: 2 after state") != NULL, g_wa_said);

	/* a wait on a register stays on the GPU (the whole buffer at once though L reads 0); control: the
	 * same buffer unpatched is cut (above) */
	hw_acb(false);
	g_arena[ACB_AT + 5] &= ~0x30u;          /* the wait's dword 1, after the 4-dword tag */
	k = (struct wa_case){ .q = 0x20, .at = ACB_AT, .dw = adw, .wide = true, .init = 0, .release = 0, .mid_ms = 60 };
	snprintf(line, sizeof line, "S32: P R%u+%u | W32 ", ACB_AT, adw);
	expect("W-A: a buffer with a wait on a register is carried out", wa_child(&k), 0);
	check_log("W-A: a wait on a register stays on the GPU, named",
		  !strcmp(g_mid, line) && strstr(g_wa_said, "on a register"), g_wa_said);

	/* operation bits not 0 (dword 1 [7:6]) stop by name, nothing submitted: the operation, the engine
	 * (dword 1 [9:8] on the graphics queue, the MEC on a compute one) and the address (av-agc/decisions.md,
	 * "Decided 2026-12-22"); both widths, memory and register space. L holds from the start, so only
	 * the stop can fail these. Controls: operation 0 in the same buffers is carried out (above, the eight
	 * functions and the graphics queue below) */
	static const struct { bool graphics, wide; uint32_t set, clear; const char *want; bool memory; } op[] = {
		{ false, true, 0x40u, 0, "operation 1 on the MEC, address ", true },
		{ false, false, 0xc0u, 0, "operation 3 on the MEC, address ", true },
		{ true, true, 0x40u, 0x300u, "operation 1 on the ME, address ", true },
		{ true, true, 0x140u, 0x300u, "operation 1 on the PFP, address ", true },
		{ true, true, 0x180u, 0x300u, "operation 2 on the PFP, address ", true },
		{ true, true, 0x140u, 0x330u, "operation 1 on the PFP, address ", false },
	};
	for (unsigned m = 0; m < sizeof op / sizeof op[0]; m++) {
		const uint32_t at = op[m].graphics ? ACB_AT + 200u : ACB_AT;
		const uint32_t odw = op[m].graphics ? hw_dcb(true, 1) : fn_acb(op[m].wide, 3, 1, op[m].wide ? ~0ull : 0xffffffffull);
		g_arena[at + 5] = (g_arena[at + 5] & ~op[m].clear) | op[m].set;
		k = (struct wa_case){ .q = op[m].graphics ? 0 : 0x20, .at = at, .dw = odw, .wide = op[m].wide, .init = 1,
				      .release = 1, .mid_ms = 20 };
		char name[160], names[160];
		snprintf(names, sizeof names, "%s%#llx%s", op[m].want,
			 (unsigned long long)(uintptr_t)(g_arena + HW_LABEL), op[m].memory ? ": only" : " (not memory");
		snprintf(name, sizeof name, "wait operation: %s, %d-bit, %s, stops by name, nothing submitted",
			 op[m].want, op[m].wide ? 64 : 32, op[m].memory ? "memory" : "registers");
		const int rc = wa_child(&k);
		check_log(name, rc == 7 && strstr(g_log, names) && !strstr(g_log, "S32") && !strstr(g_log, "P R"), g_log);
	}

	/* the eight functions, both widths: L at a value that does not meet the wait, then one that
	 * does. A 32-bit L has 1 in the dword beside it (an 8-byte read would see 0x1_0000000x); a
	 * 64-bit reference has a high dword (a 4-byte read would miss it). Function 0 holds at once;
	 * function 7 stops by name. */
	for (int wide = 0; wide < 2; wide++) {
		const uint64_t r = wide ? 0x100000005ull : 5u, mask = wide ? ~0ull : 0xffffffffull;
		static const int64_t no[7] = { 0, 0, 1, 1, 0, -1, 0 }, yes[7] = { 0, -1, 0, 0, 1, 0, 1 };
		for (unsigned f = 0; f < 8; f++) {
			const uint32_t fdw = fn_acb(wide, f, r, mask);
			snprintf(first, sizeof first, "S32: P R%u+4 | W32 ", ACB_AT);
			snprintf(want, sizeof want, "%sS32: P R%u+%u | W32 ", first, ACB_AT + (wide ? 13u : 11u),
				 fdw - (wide ? 13u : 11u));
			k = (struct wa_case){ .q = 0x20, .at = ACB_AT, .dw = fdw, .wide = wide, .init = f < 7 ? r + no[f] : 0,
					      .release = f < 7 ? r + yes[f] : 0, .mid_ms = 40 };
			int rc = wa_child(&k);
			char what[160];
			snprintf(what, sizeof what, "W-A: function %u, %d-bit", f, wide ? 64 : 32);
			if (f == 7) {
				expect(what, rc, 7);
				check_log("W-A: function 7 stops by name, nothing submitted", strstr(g_log, "compare function 7") &&
					  !strstr(g_log, "S32"), g_log);
				continue;
			}
			expect(what, rc, 0);
			snprintf(what, sizeof what, "W-A: function %u, %d-bit: %s", f, wide ? 64 : 32,
				 f ? "not released by a value that does not meet it, then released" : "holds at once");
			check_log(what, !strcmp(g_mid, f ? first : want) && !strcmp(g_log, want), g_log);
		}
	}
	/* the mask: function 3, 64-bit, reference 0x1_00000000 under mask 0xffffffff_00000000: 0x2_00000000
	 * (another value) does not release it, 0x1_00000007 does (the low dword masked off) */
	{
		const uint32_t fdw = fn_acb(true, 3, 0x100000000ull, 0xffffffff00000000ull);
		snprintf(first, sizeof first, "S32: P R%u+4 | W32 ", ACB_AT);
		k = (struct wa_case){ .q = 0x20, .at = ACB_AT, .dw = fdw, .wide = true, .init = 0x200000000ull,
				      .release = 0x100000007ull, .mid_ms = 40 };
		expect("W-A: the mask, carried out", wa_child(&k), 0);
		check_log("W-A: the mask: another value does not release, a value equal under the mask does",
			  !strcmp(g_mid, first) && count_of(g_log, "S32:") == 2, g_log);
	}

	/* the graphics queue the same way (sceAgcDcbWaitRegMem: title D's graphics context) */
	const uint32_t gdw = hw_dcb(true, 1);
	k = (struct wa_case){ .q = 0, .at = ACB_AT + 200, .dw = gdw, .wide = true, .init = 0, .release = 1, .mid_ms = 100 };
	snprintf(first, sizeof first, "P R%u+4 | W42 ", ACB_AT + 200);
	parts_log(want, sizeof want, 0, ACB_AT + 200, gdw, "", "");
	expect("W-A: a graphics buffer that opens with a wait is carried out", wa_child(&k), 0);
	check_log("W-A: the graphics queue: the part before the wait, then the rest once L holds",
		  !strcmp(g_mid, first) && !strcmp(g_log, want), g_log);
}

/* wa_tests' B1 cases, a case group of their own (main, g_groups): their buffers built again here */
static void wa_b1_tests(void)
{
	char line[320];
	struct wa_case k;
	const uint32_t gdw = hw_dcb(true, 1);

	/* B1 (sdk/PROPOSAL-vm-unmap-sync/proposal.md Amendment 1): what the queued work names, asked
	 * while a compute buffer is held at its wait carried on the CPU: its label (2, at the label);
	 * controls: the ranges right above and below the label, the factor ring with no graphics buffer
	 * queued, and the label after the release and the drain are not named. Then the graphics queue
	 * held the same way: the ring is named (1) while its buffer is queued, not after the drain */
	const uint32_t adw = hw_acb(false);
	k = (struct wa_case){ .q = 0x20, .at = ACB_AT, .dw = adw, .wide = true, .names = true, .init = 0, .release = 1,
			      .mid_ms = 100 };
	expect("B1: the names asked with a held compute buffer", wa_child(&k), 0);
#define NM_LINE() snprintf(line, sizeof line, "label %d (at it %d), above %d, below %d, ring %d; after the drain: " \
			   "label %d, ring %d", g_cq_hold[WA_NM_LABEL], g_cq_hold[WA_NM_AT], g_cq_hold[WA_NM_ABOVE], \
			   g_cq_hold[WA_NM_BELOW], g_cq_hold[WA_NM_RING], g_cq_hold[WA_NM_LABEL_AFTER], \
			   g_cq_hold[WA_NM_RING_AFTER])
	NM_LINE();
	check_log("B1: the held wait's label is named (2, at the label)",
		  g_cq_hold[WA_NM_LABEL] == 2 && g_cq_hold[WA_NM_AT] == 1, line);
	check_log("B1 control: the ranges right above and below the label are not named",
		  g_cq_hold[WA_NM_ABOVE] == 0 && g_cq_hold[WA_NM_BELOW] == 0, line);
	check_log("B1 control: the factor ring is not named with no graphics buffer queued", g_cq_hold[WA_NM_RING] == 0, line);
	check_log("B1 control: after the release and the drain the label is not named", g_cq_hold[WA_NM_LABEL_AFTER] == 0,
		  line);
	check_log("W-A: the held buffer is carried out afterwards", count_of(g_log, "S32:") == 2, g_log);
	k = (struct wa_case){ .q = 0, .at = ACB_AT + 200, .dw = gdw, .wide = true, .names = true, .init = 0, .release = 1,
			      .mid_ms = 100 };
	expect("B1: the names asked with a held graphics buffer", wa_child(&k), 0);
	NM_LINE();
	check_log("B1: the factor ring is named (1) while a graphics buffer is queued", g_cq_hold[WA_NM_RING] == 1, line);
	check_log("B1: the held graphics buffer's label is named", g_cq_hold[WA_NM_LABEL] == 2, line);
	check_log("B1 control: after the drain the ring is not named", g_cq_hold[WA_NM_RING_AFTER] == 0, line);
#undef NM_LINE
	/* B1, a cut already passed and a buffer behind the head (AGC_NAMES_MUTATION 1 scans the running
	 * buffer from its first cut, 2 only the head buffer: each fails its check below) */
#define NM2_LINE() snprintf(line, sizeof line, "held: L1 %d, L2 %d; first wait passed %d: L1 %d, L2 %d; after the " \
			    "drain: L1 %d, L2 %d", g_cq_hold[NM2_L1], g_cq_hold[NM2_L2], g_cq_hold[NM2_PASSED], \
			    g_cq_hold[NM2_L1_PAST], g_cq_hold[NM2_L2_PAST], g_cq_hold[NM2_L1_AFTER], g_cq_hold[NM2_L2_AFTER])
	expect("B1: a buffer with waits on two labels is carried out", nm2_child(false), 0);
	NM2_LINE();
	check_log("B1: held at its first wait, both waits' labels are named", g_cq_hold[NM2_L1] == 2 &&
		  g_cq_hold[NM2_L2] == 2, line);
	check_log("B1: the first wait passed (the part between the waits on the GPU)", g_cq_hold[NM2_PASSED] == 1, line);
	check_log("B1 past: a label whose wait already passed in the running buffer is not named",
		  g_cq_hold[NM2_PASSED] == 1 && g_cq_hold[NM2_L1_PAST] == 0, line);
	check_log("B1 control: the second wait's label, still ahead, is named", g_cq_hold[NM2_L2_PAST] == 2, line);
	check_log("B1 control: after the drain neither label is named", g_cq_hold[NM2_L1_AFTER] == 0 &&
		  g_cq_hold[NM2_L2_AFTER] == 0, line);
	expect("B1: a buffer queued behind a held one is carried out", nm2_child(true), 0);
	NM2_LINE();
	check_log("B1: the held head buffer's label is named", g_cq_hold[NM2_L1] == 2, line);
	check_log("B1 behind: the label of a buffer queued behind the head is named", g_cq_hold[NM2_L2] == 2, line);
	check_log("B1 control: after the drain the label behind is not named", g_cq_hold[NM2_L2_AFTER] == 0, line);
#undef NM2_LINE
}

/* wa_tests' W4-a cases and those after them, a case group of their own (main, g_groups) */
static void wa_rest_tests(void)
{
	char line[320];
	struct wa_case k;

	/* W4-a: no limit; a line once a hold passes 2 s; the report names the held buffer and the
	 * queue's state, and after the release says nothing is pending (the control: the report reads
	 * the state, it does not print a fixed line) */
	const uint32_t adw = hw_acb(false);
	k = (struct wa_case){ .q = 0x20, .at = ACB_AT, .dw = adw, .wide = true, .report = true, .init = 0, .release = 1,
			      .mid_ms = 100, .extra_ms = 2300 };
	expect("W-A: a hold of 2.4 s is carried out (no limit)", wa_child(&k), 0);
	snprintf(line, sizeof line, "[waits] queue 0x20 buffer #1 held 2 s at its wait at dword 4 on %#" PRIx64
		 " (function 5, reference 0x1, mask 0xffffffffffffffff): it reads 0", arena_at(HW_LABEL));
	check_log("W4-a: a line when the hold passes 2 s", count_of(g_wa_said, line) == 1, g_wa_said);
	check_log("W4-a: the end of the hold is logged", strstr(g_wa_said, "[waits] queue 0x20 buffer #1: its wait at dword 4 "
		  "held after") != NULL, g_wa_said);
	snprintf(line, sizeof line, "[waits] queue 0x20: 1 buffer(s) pending, the first #1 HELD");
	check_log("W4-a: the report names the held buffer, its wait and the queue's state", strstr(g_wa_said, line) &&
		  strstr(g_wa_said, "nothing of it on the GPU; last handed over #1, last finished #0; 0 title thread(s) "
		  "blocked handing over (a queue takes 8)"), g_wa_said);
	/* the stop's report of the pending buffers (ariel_agc_submit_report_pending): the held one, its
	 * opening wait with the value there now; after the release it prints nothing (the control: it
	 * reads the queues, it does not print a fixed line) */
	check_log("pending: the held buffer named, its opening wait on the CPU", strstr(g_wa_said,
		  "[pending] queue 0x20 buffer #1 (") && strstr(g_wa_said, "), the first, HELD at a wait on the CPU: 1 "
		  "wait(s) at its opening on the CPU"), g_wa_said);
	snprintf(line, sizeof line, "[pending]   #1 opening wait at dword 4 on %#" PRIx64 " (now 0): function 5, "
		 "reference 0x1", arena_at(HW_LABEL));
	check_log("pending: the opening wait with the label's value", strstr(g_wa_said, line) != NULL, g_wa_said);
	check_log("pending control: one report while held, none after the release",
		  count_of(g_wa_said, "[pending] queue 0x20 buffer #1 (") == 1, g_wa_said);
	check_log("W4-a control: after the release the report says no buffer is pending", strstr(g_wa_said,
		  "[waits] queue 0x20: no buffer pending; last handed over #1, last finished #1") != NULL, g_wa_said);
	check_log("W4-a: and the run's count of holds", strstr(g_wa_said, "carried out on the CPU (amendment 2, W-A): 1, 1 of "
		  "them held") != NULL, g_wa_said);
	/* W4-a: one line every interval after the first. The times shortened (first 100 ms, then every
	 * 400 ms), a hold of about 1500 ms: lines at 100, 500, 900, 1300 ms, each 200 ms from the hold's
	 * end or the next line (1700 ms). Control: the interval 10 s, the same hold gives the first line
	 * alone */
	hw_acb(false);
	snprintf(line, sizeof line, "[waits] queue 0x20 buffer #1 held ");
	k = (struct wa_case){ .q = 0x20, .at = ACB_AT, .dw = adw, .wide = true, .init = 0, .release = 1, .mid_ms = 100,
			      .extra_ms = 1400, .first_ms = 100, .again_ms = 400 };
	expect("W4-a: a hold of 1500 ms with the lines' times shortened", wa_child(&k), 0);
	char got[64];
	snprintf(got, sizeof got, "%u line(s)", count_of(g_wa_said, line));
	check_log("W4-a: after the first line, one more every interval (4 in 1500 ms)", count_of(g_wa_said, line) == 4, got);
	k.again_ms = 10000;
	expect("W4-a control: the same hold, the interval 10 s", wa_child(&k), 0);
	snprintf(got, sizeof got, "%u line(s)", count_of(g_wa_said, line));
	check_log("W4-a control: the first line alone", count_of(g_wa_said, line) == 1, got);

	/* function 7 stops by name wherever the wait is: after state, with operation bits, on a register
	 * (mem_space 0) and predicated (header bit 0), the last three in the opening (each would
	 * otherwise go to the GPU and never end). Controls: function 6 in each of those positions does
	 * not stop and runs as the job the rules give it: the whole buffer, the wait left on the GPU; with
	 * operation bits it stops for them, not for the function */
	static const char *const where[4] = { "after state", "with operation bits", "on a register", "predicated" };
	for (int m = 0; m < 8; m++) {
		const int pos = m % 4, f = m < 4 ? 7 : 6;
		uint32_t sdw2 = hw_acb(pos == 0);
		uint32_t *b = g_arena + ACB_AT, wat = 0;
		while (wat < sdw2 && ((b[wat] >> 8) & 0xffu) != 0x93u)
			wat += ((b[wat] >> 16) & 0x3fffu) + 2u;
		b[wat + 1] = (b[wat + 1] & ~7u) | (uint32_t)f;
		if (pos == 1)
			b[wat + 1] |= 0x40u;            /* operation 1, dword 1 [7:6] */
		if (pos == 2)
			b[wat + 1] &= ~0x30u;           /* mem_space 0, dword 1 [5:4] */
		if (pos == 3)
			b[wat] |= 1u;                   /* PREDICATE, the header's bit 0 */
		k = (struct wa_case){ .q = 0x20, .at = ACB_AT, .dw = sdw2, .wide = true, .init = 0, .release = 0, .mid_ms = 40 };
		int rc = wa_child(&k);
		char name[160];
		snprintf(line, sizeof line, "S32: P R%u+%u | W32 ", ACB_AT, sdw2);
		if (f == 7) {
			snprintf(name, sizeof name, "W-A: function 7 %s stops by name, nothing submitted", where[pos]);
			check_log(name, rc == 7 && strstr(g_log, "compare function 7") && !strstr(g_log, "S32"), g_log);
		} else if (pos == 1) {
			check_log("W-A control: function 6 with operation bits stops for the operation", rc == 7 &&
				  strstr(g_log, "operation 1 on the MEC") && !strstr(g_log, "compare function"), g_log);
		} else {
			snprintf(name, sizeof name, "W-A control: function 6 %s does not stop, the whole buffer one job",
				 where[pos]);
			check_log(name, rc == 0 && !strcmp(g_log, line), g_log);
		}
	}

	/* the GPU time of a frame whose graphics buffer is cut by a wait carried on the CPU: the two
	 * jobs' GPU time, not the hold between them. The buffer: nop 4, the wait on L, nop 4, flip 0.
	 * Job 1 (the nop before the wait): stamps 1000..3000 (2 us); job 2: start 1000000 (after the
	 * hold), flip's mark 1004000, end 1004500: the flip's frame 2000 + 4000 = 6000 ns. Control: the
	 * same stamps through the split as one job (job 2's start not taken) give the hold's span */
	{
		uint32_t *w = g_arena + 3072;
		struct cb c;
		memset(&c, 0, sizeof c);
		c.bottom = c.cursor_up = w;
		c.top = c.cursor_down = w + 128;
		sceAgcCbNop(&c, 4);
		sceAgcDcbWaitRegMem(&c, 1, 5, 0, 0, g_arena + HW_LABEL, 1, ~0ull, 400);
		sceAgcCbNop(&c, 4);
		sceAgcDcbSetFlip(&c, 1, 0, 3, 7);
		uint32_t fdw = (uint32_t)(c.cursor_up - w);
		static uint64_t parts[2][AGC_STAMPS];
		memset(parts, 0, sizeof parts);
		parts[0][AGC_STAMP_START] = 1000, parts[0][AGC_STAMP_END] = 3000;
		/* the flip is cut 1 of the buffer, slot 0 of its part (the slots restart in each part) */
		parts[1][AGC_STAMP_START] = 1000000, parts[1][AGC_STAMP_MARK(0)] = 1004000, parts[1][AGC_STAMP_END] = 1004500;
		g_stamp_parts = parts;
		g_stamp_nparts = 2;
		g_stamp_jobs = 0;
		g_stamps_on = true;
		k = (struct wa_case){ .q = 0, .at = 3072, .dw = fdw, .wide = true, .init = 0, .release = 1, .mid_ms = 50 };
		int rc = wa_child(&k);
		g_stamps_on = false;
		g_stamp_parts = NULL;
		check_log("W-A: a cut graphics buffer gives two jobs, each with its stamps' IBs", rc == 0 &&
			  count_of(g_log, "S0 P ") == 2 && count_of(g_log, " S1 | ") == 2, g_log);
		check_log("W-A: the frame's GPU time is the two jobs' (6000 ns), not the hold between them",
			  strstr(g_log, "F1,0,3 G6000,0,1 ") != NULL, g_log);
		struct agc_split s;
		struct agc_gpu_frame f = { 0 };
		ariel_agc_split_init(&s);
		ariel_agc_split_start(&s, 1000);
		ariel_agc_split_end(&s, 3000);
		ariel_agc_split_mark(&s, 1004000, true, 0, true, &f);  /* job 2's start not taken */
		expect("W-A control: read as one job the same stamps give the hold's span (1003000 ns)",
		       (long long)f.title_ns, 1003000);
	}
	printf("[agcsubmit] W-A: a wait on memory in a buffer's opening is carried out on the CPU between two jobs; after "
	       "state or on a register it stays on the GPU; function 7 and operation bits stop anywhere; no limit, "
	       "reported; a cut frame's GPU time is its jobs'\n");
}

/*
 * The GL2 write-back (sdk/PROPOSAL-compute-queue/amendment-3.md). One child per case: the buffer
 * that opens with a wait on L (>= 1; compute: hw_acb on queue 0x20, its tag then the wait;
 * graphics: hw_dcb(true), its tag then the wait), L at `init`; hidden_ms after the hand-over the fake's
 * other queue leaves 1 "in the GL2" (g_wbf->hidden), which reaches L only at a write-back's
 * hand-over; the child looks for the part after the wait for up to look_ms, then writes L itself
 * (so every case ends), drains and prints the queues' report. *passed: the part after the wait
 * reached the GPU before the child's own write.
 */
/* when > 0 (the outstanding case): the hold's first line after this many ms, and the queues' report
 * also while the wait is still held, before the child writes L */
static int g_wb_held_ms;
/* amendment 4: the fake's wb_vm (wb_fake vm: 0 none, 1 made, -1 not made) and the title's VM
 * blocked (wb_fake title_blocked) for the next wb_child */
static int g_wb_vm_mode, g_wb_title_blocked;
/* when set (the earlier hold's case): a second buffer on the same queue (slot 1) that opens with a
 * wait on L >= 2, handed over after the first; the child looks for the whole look_ms and ends it by
 * writing 2 (no write-back sets L after that: hidden cleared first) */
static bool g_wb_second;
static uint32_t hw_acb2(void)
{
	uint32_t *b = g_arena + ACB_AT + 200u;
	memset(b, 0, 200 * 4);
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = b;
	c.top = c.cursor_down = b + 200;
	sceAgcAcbWaitRegMem(&c, 1, 5, 0, g_arena + HW_LABEL, 2, ~0ull, 400);
	sceAgcCbNop(&c, 4);
	return (uint32_t)(c.cursor_up - b);
}
static int wb_child(uint32_t q, uint64_t init, int hidden_ms, int fence_us, bool refuse, int look_ms, bool *passed)
{
	const uint32_t at = q ? ACB_AT : ACB_AT + 200u, dw = q ? hw_acb(false) : hw_dcb(true, 0);
	const uint32_t dw2 = g_wb_second ? hw_acb2() : 0;
	memset(g_arena + HW_LABEL, 0, 16 * 4);
	label_set(true, init);
	g_log[0] = 0;
	memset(g_labels, 0, sizeof g_labels);
	g_wait_rc = 0;
	g_lost_mark = -1;
	for (unsigned i = 0; i < AGC_CQ_END; i++)
		g_cq_hold[i] = 0;
	memset((void *)g_wbf, 0, sizeof *g_wbf);
	g_wbf->on = 1;
	g_wbf->vm = g_wb_vm_mode;
	g_wbf->title_blocked = g_wb_title_blocked;
	g_wbf->refuse = refuse;
	g_wbf->fence_us = fence_us;
	g_cq_hold[WB_PASSED] = 0;
	char out[] = "/tmp/test_agc_submit_wb_XXXXXX";
	int fd = mkstemp(out);
	if (fd < 0)
		return 99;
	close(fd);
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		freopen(out, "w", stdout);
		alarm(10);
		if (g_wb_held_ms > 0)
			ariel_agc_submit_hold_lines((uint64_t)g_wb_held_ms * 1000000ull, 10000000000ull);
		struct agc_submit_packet pk = { g_arena + at, dw, 0, { 0 } };
		g_wbf->t0_ns = mono_ns();
		if (q)
			sceAgcDriverSubmitAcb(q, &pk);
		else
			sceAgcDriverSubmitDcb(&pk);
		if (g_wb_second) {
			struct agc_submit_packet p2 = { g_arena + ACB_AT + 200u, dw2, 0, { 0 } };
			sceAgcDriverSubmitAcb(q, &p2);
		}
		struct timespec th = { 0, (long)hidden_ms * 1000000L };
		nanosleep(&th, NULL);
		g_wbf->hidden_ns = mono_ns();
		g_wbf->hidden = 1;
		bool got = false;
		for (int i = 0; i < look_ms && (!got || g_wb_second); i++) {
			struct timespec t1 = { 0, 1000000L };
			nanosleep(&t1, NULL);
			pthread_mutex_lock(&g_loglock);
			got = count_of(g_log, q ? "S32: P" : "P R") == 2;
			pthread_mutex_unlock(&g_loglock);
		}
		g_cq_hold[WB_PASSED] = got;
		if (g_wb_held_ms > 0)
			ariel_agc_submit_report_queues();
		g_wbf->hidden = 0;
		label_set(true, g_wb_second ? 2 : 1);
		ariel_agc_submit_drain();
		ariel_agc_submit_report_queues();
		fflush(stdout);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	g_wbf->on = 0;
	*passed = g_cq_hold[WB_PASSED] == 1;
	FILE *f = fopen(out, "r");
	size_t got = f ? fread(g_wa_said, 1, sizeof g_wa_said - 1, f) : 0;
	g_wa_said[got] = 0;
	if (f)
		fclose(f);
	unlink(out);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* the smallest gap between two hand-overs (ns), UINT64_MAX with fewer than two */
static uint64_t wb_min_gap(void)
{
	uint64_t m = UINT64_MAX;
	for (unsigned i = 1; i < g_wbf->n && i < 200u; i++)
		if (g_wbf->at_ns[i] - g_wbf->at_ns[i - 1] < m)
			m = g_wbf->at_ns[i] - g_wbf->at_ns[i - 1];
	return m;
}

/* the report's count of write-backs handed over, or -1 */
static long wb_reported(void)
{
	const char *r = strstr(g_wa_said, "missed (amendment 3): ");
	return r ? strtol(r + strlen("missed (amendment 3): "), NULL, 10) : -1;
}

/*
 * Checks: a held wait whose label becomes visible only at a write-back ends (compute and graphics
 * queues); the first write-back at the first miss, the next ones at least the period (1 ms, less
 * 0.1 ms of clock reading) apart, at most one outstanding (a fence of 5 ms spaces them 5 ms); the
 * count in the report and one line per buffer; a wait that holds at once hands over none; a
 * refused hand-over is reported once and the wait is polled on (the case ends when the label is
 * written). Control: AGC_WB_MUTATION=1 (test_agc_submit_m7) hands over no write-back, and the three
 * "reaches the GPU" checks fail.
 */
static void wb_tests(void)
{
	bool passed = false;
	char what[200];
	/* compute queue 0x20: fence 0.3 ms (the board's 0.11-0.29 ms), the hidden write 20 ms in */
	expect("write-back: compute, the case ends", wb_child(0x20, 0, 20, 300, false, 200, &passed), 0);
	check_log("write-back: compute: the part after the wait reaches the GPU once a write-back makes L visible",
		  passed, g_log);
	snprintf(what, sizeof what, "write-back: compute: handed over at the first miss and again while it missed (%u)",
		 g_wbf->n);
	check_log(what, g_wbf->n >= 2u && g_wbf->at_ns[0] < g_wbf->hidden_ns && g_wbf->at_ns[0] - g_wbf->t0_ns < 50000000ull &&
		  strstr(g_log, "WB32 "), g_log);
	snprintf(what, sizeof what, "write-back: compute: at least the period apart (smallest gap %.3f ms) and at most "
		 "one outstanding (%u)", wb_min_gap() / 1e6, g_wbf->max_out);
	check_log(what, wb_min_gap() >= 900000ull && g_wbf->max_out == 1u, g_log);
	check_log("write-back: compute: at most one per ms from the first to the hidden write, then the one that shows it",
		  g_wbf->n <= (g_wbf->hidden_ns - g_wbf->at_ns[0]) / 1000000u + 2u, g_log);
	check_log("write-back: compute: the count in the report and one line for the buffer",
		  wb_reported() == (long)g_wbf->n && count_of(g_wa_said, "GL2 write-back job(s) (amendment 3;") == 1,
		  g_wa_said);

	/* one outstanding: a fence of 5 ms spaces the hand-overs 5 ms apart */
	expect("write-back: a slow fence, the case ends", wb_child(0x20, 0, 30, 5000, false, 200, &passed), 0);
	check_log("write-back: a slow fence: the part after the wait reaches the GPU", passed, g_log);
	snprintf(what, sizeof what, "write-back: a slow fence: no hand-over before the last one's fence (smallest gap "
		 "%.3f ms, %u outstanding at most, %u in all)", wb_min_gap() / 1e6, g_wbf->max_out, g_wbf->n);
	check_log(what, g_wbf->n >= 2u && wb_min_gap() >= 4900000ull && g_wbf->max_out == 1u, g_log);

	/* the graphics queue: a buffer that opens with the wait */
	expect("write-back: graphics, the case ends", wb_child(0, 0, 20, 300, false, 200, &passed), 0);
	check_log("write-back: graphics: the part after the wait reaches the GPU once a write-back makes L visible",
		  passed, g_log);
	check_log("write-back: graphics: handed over on the graphics queue", g_wbf->n >= 2u && strstr(g_log, "WB0 ") &&
		  wb_min_gap() >= 900000ull && g_wbf->max_out == 1u, g_log);

	/* a wait that holds at once: none */
	expect("write-back: a wait that holds at once, the case ends", wb_child(0x20, 1, 20, 300, false, 200, &passed), 0);
	check_log("write-back: a wait that holds at once hands over no write-back", passed && g_wbf->n == 0u &&
		  !strstr(g_log, "WB") && wb_reported() == 0, g_log);

	/* refused: reported once, the wait polled on until L is written (no hang) */
	expect("write-back: refused hand-overs, the case still ends once L is written",
	       wb_child(0x20, 0, 20, 300, true, 60, &passed), 0);
	check_log("write-back: refused: nothing passes before L is written, the refusal named once, tried again",
		  !passed && g_wbf->refused >= 2u &&
		  count_of(g_wa_said, "the GL2 write-back job was refused (-5); the wait is polled on") == 1, g_wa_said);

	/* run screen2's stop (amendment 3, "Run screen2"): a write-back whose fence never signals (10 s
	 * here, past the case) stops the write-backs (one outstanding), so the value left in the GL2 is
	 * never shown; the held line (after 40 ms) and the queues' report while held (about 100 ms)
	 * name it: 1 handed over, 0 seen done, its fence 1 and its age. The case ends when the child
	 * writes L. Control: AGC_WB_MUTATION=1 (test_agc_submit_m7) hands over none, and these fail */
	g_wb_held_ms = 40;
	expect("write-back: a fence that never signals, the case ends once L is written",
	       wb_child(0x20, 0, 5, 10000000, false, 100, &passed), 0);
	g_wb_held_ms = 0;
	check_log("write-back outstanding: nothing passes before L is written, one handed over", !passed && g_wbf->n == 1u,
		  g_wa_said);
	/* each line on its own (the held line, then the queue's line of the report) */
	static char hl_[1024], rq_[1024];
	const char *hl = strstr(g_wa_said, "[waits] queue 0x20 buffer #1 held "), *rq = strstr(g_wa_said,
			 "[waits] queue 0x20: 1 buffer(s) pending, the first #1 HELD");
	if (hl)
		hl = memcpy(hl_, hl, strcspn(hl, "\n") < sizeof hl_ ? strcspn(hl, "\n") : sizeof hl_ - 1);
	if (rq)
		rq = memcpy(rq_, rq, strcspn(rq, "\n") < sizeof rq_ ? strcspn(rq, "\n") : sizeof rq_ - 1);
	const char *ho = hl ? strstr(hl, "outstanding for ") : NULL;
	double age = ho ? strtod(ho + strlen("outstanding for "), NULL) : -1;
	snprintf(what, sizeof what, "write-back outstanding: the held line names the fence and its age (%.1f ms, at "
		 "least 30)", age);
	check_log(what, hl && strstr(hl, "1 handed over, 0 seen done, fence 1 outstanding for ") && age >= 30.0 &&
		  strstr(hl, " ms; the longest hand-over in the run "), g_wa_said);
	ho = rq ? strstr(rq, "outstanding for ") : NULL;
	age = ho ? strtod(ho + strlen("outstanding for "), NULL) : -1;
	snprintf(what, sizeof what, "write-back outstanding: the queues' report while held names it too (%.1f ms, at "
		 "least 80)", age);
	check_log(what, rq && strstr(rq, "GL2 write-backs in this hold (amendment 3): 1 handed over, 0 seen done, fence 1 "
		  "outstanding for ") && age >= 80.0, g_wa_said);
	check_log("write-back outstanding: the run's report gives the longest hand-over and fence look",
		  strstr(g_wa_said, "fence reads that failed: 0; the longest hand-over ") &&
		  strstr(g_wa_said, " ms, fence look "), g_wa_said);

	/* a write-back left outstanding by an earlier hold (the review of the 2026-12-08 commit): buffer #1's hold ends
	 * at the write-back that shows L (its fence 60 ms), so buffer #2's hold (L >= 2, written only by
	 * the child) starts with it outstanding. The held line (40 ms into #2's hold) names it as an
	 * earlier hold's, 0 handed over in this hold; the report while held (the child's look, 220 ms)
	 * counts only #2's own hand-overs, never more seen than handed over. Before this, the held line
	 * said "0 handed over, 0 seen done, fence N outstanding" as if #2's, and once that fence
	 * signaled it was counted seen in #2's hold */
	g_wb_held_ms = 40;
	g_wb_second = true;
	expect("write-back from an earlier hold: the case ends once L is written",
	       wb_child(0x20, 0, 5, 60000, false, 220, &passed), 0);
	g_wb_second = false;
	g_wb_held_ms = 0;
	hl = strstr(g_wa_said, "[waits] queue 0x20 buffer #2 held ");
	rq = strstr(g_wa_said, "[waits] queue 0x20: 1 buffer(s) pending, the first #2 HELD");
	if (hl)
		hl = memcpy(hl_, hl, strcspn(hl, "\n") < sizeof hl_ ? strcspn(hl, "\n") : sizeof hl_ - 1);
	if (rq)
		rq = memcpy(rq_, rq, strcspn(rq, "\n") < sizeof rq_ ? strcspn(rq, "\n") : sizeof rq_ - 1);
	check_log("write-back from an earlier hold: #2's held line names it so, none handed over in this hold",
		  hl && strstr(hl, "in this hold (amendment 3): 0 handed over, 0 seen done, fence ") &&
		  strstr(hl, " (handed over in an earlier hold) outstanding for "), g_wa_said);
	const char *cnt = rq ? strstr(rq, "in this hold (amendment 3): ") : NULL;
	unsigned given = 0, seen = 99;
	if (cnt)
		sscanf(cnt, "in this hold (amendment 3): %u handed over, %u seen done", &given, &seen);
	snprintf(what, sizeof what, "write-back from an earlier hold: the report while #2 is held counts #2's own (%u "
		 "handed over, %u seen done)", given, seen);
	check_log(what, cnt && given >= 1u && seen <= given && !strstr(rq, "earlier hold"), g_wa_said);
	printf("[agcsubmit] write-back: a held wait on a label left in the GL2 ends after a write-back job, one at a time, "
	       "1 ms apart; one that never finishes is named with its age, one from an earlier hold as such\n");
}

/*
 * Amendment 4 (G4-A): every write-back from the system's own VM. With the title's VM blocked (run
 * screen2's inference: a write-back on the held queue's own context neither shows the value nor
 * signals), a held wait on a compute and on the graphics queue still passes, every write-back
 * handed to AGC_WB_SYSTEM_VM and its fence looked at there, none to the held queue's context; the
 * lines name the VM. When the VM cannot be made (wb_vm -8): named once, the write-backs go on the
 * held queue's own context (amendment 3) and the wait still passes; wb_vm is asked again at each
 * hand-over (its answer cached by the backend). Control: AGC_WB_MUTATION=2 (test_agc_submit_m8)
 * hands them to the held queue as amendment 3, and the "write-back VM:" checks fail.
 */
static void wb_vm_tests(void)
{
	bool passed = false;
	char what[220];
	g_wb_vm_mode = 1;
	g_wb_title_blocked = 1;
	expect("write-back VM: compute, the case ends", wb_child(0x20, 0, 20, 300, false, 200, &passed), 0);
	check_log("write-back VM: compute: the part after the wait passes with the title's VM blocked", passed, g_wa_said);
	snprintf(what, sizeof what, "write-back VM: compute: every write-back from the system's own VM (%u), none on the "
		 "held queue's context (%u), fences looked at there (%u, %u elsewhere)", g_wbf->n_vm, g_wbf->n_own,
		 g_wbf->look_vm, g_wbf->look_own);
	check_log(what, g_wbf->n_vm >= 2u && g_wbf->n_own == 0u && g_wbf->look_vm >= 1u && g_wbf->look_own == 0u &&
		  g_wbf->max_out == 1u, g_wa_said);
	check_log("write-back VM: compute: the buffer's line and the run's count name the system's own VM",
		  count_of(g_wa_said, "GL2 write-back job(s) (amendment 3; from the system's own VM (amendment 4);") == 1 &&
		  strstr(g_wa_said, "fence look ") && count_of(g_wa_said, "ms; write-backs from the system's own VM (amendment 4)") >= 1,
		  g_wa_said);

	expect("write-back VM: graphics, the case ends", wb_child(0, 0, 20, 300, false, 200, &passed), 0);
	snprintf(what, sizeof what, "write-back VM: graphics: passes with the title's VM blocked, every write-back from the "
		 "system's own VM (%u), none on the graphics context (%u)", g_wbf->n_vm, g_wbf->n_own);
	check_log(what, passed && g_wbf->n_vm >= 2u && g_wbf->n_own == 0u && g_wbf->look_own == 0u, g_wa_said);

	/* the VM not made: amendment 3's path, named once (the title's VM not blocked here) */
	g_wb_vm_mode = -1;
	g_wb_title_blocked = 0;
	expect("write-back VM not made: the case ends", wb_child(0x20, 0, 20, 300, false, 200, &passed), 0);
	snprintf(what, sizeof what, "write-back VM: not made: named once, the write-backs on the held queue's own context "
		 "(%u, %u from the VM), the wait passes; wb_vm asked at each hand-over (%u)", g_wbf->n_own, g_wbf->n_vm,
		 g_wbf->vm_calls);
	check_log(what, passed && g_wbf->n_own >= 2u && g_wbf->n_vm == 0u && g_wbf->vm_calls == g_wbf->n &&
		  count_of(g_wa_said, "[waits] the GL2 write-back's own VM could not be made (-8): write-backs go on the held "
			   "queue's own context (amendment 3)") == 1 &&
		  strstr(g_wa_said, "ms; write-backs on the held queues' own contexts (the system's VM could not be made)"),
		  g_wa_said);
	g_wb_vm_mode = 0;
	printf("[agcsubmit] write-back VM (amendment 4): every write-back from the system's own VM, the held wait passes "
	       "with the title's VM blocked; a VM not made is named once and amendment 3's path taken\n");
}

/*
 * Fix A (research/teardown-freeze.md, section 6): a stop settles the queues before its exit. Run 15's
 * exchange: compute #1205 held on the CPU at its opening wait until graphics #1361 writes the value,
 * which reaches the CPU only after a GL2 write-back; with the exit right at the stop the hold was
 * never handed over and #1361 could never finish. Here the fake's other queue leaves the value in the
 * GL2 (g_wbf->hidden) 20 ms after the stop began, as #1361 would; the settle must let the worker hand
 * write-backs over and carry the part after the wait out before the exit.
 * worker_stop false: a title thread stops (the child's main thread, 5 ms after the hand-over);
 * true: the graphics worker stops (a graphics buffer whose fence wait fails, handed over after the
 * compute one): its own queue is not waited for. The child's exit status.
 */
static void *stop_hidden_thread(void *arg)
{
	(void)arg;
	struct timespec t = { 0, 20000000L };
	nanosleep(&t, NULL);
	g_wbf->hidden = 1;
	return NULL;
}

static int stop_settle_child(bool worker_stop)
{
	const uint32_t dw = hw_acb(false), gdw = hw_dcb(false, 0);
	memset(g_arena + HW_LABEL, 0, 16 * 4);
	label_set(true, 0);
	g_log[0] = 0;
	memset(g_labels, 0, sizeof g_labels);
	g_wait_rc = worker_stop ? -5 : 0;
	g_lost_mark = -1;
	for (unsigned i = 0; i < AGC_CQ_END; i++)
		g_cq_hold[i] = 0;
	memset((void *)g_wbf, 0, sizeof *g_wbf);
	g_wbf->on = 1;
	g_wbf->fence_us = 300;
	memset((void *)g_ss, 0, sizeof *g_ss);
	g_ss->on = 1;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		freopen("/dev/null", "w", stdout);
		alarm(10);
		struct agc_submit_packet pk = { g_arena + ACB_AT, dw, 0, { 0 } };
		sceAgcDriverSubmitAcb(0x20, &pk);
		pthread_t t;
		if (pthread_create(&t, NULL, stop_hidden_thread, NULL))
			_exit(4);
		if (worker_stop) {
			struct agc_submit_packet gp = { g_arena + ACB_AT + 200u, gdw, 0, { 0 } };
			sceAgcDriverSubmitDcb(&gp);
			struct timespec forever = { 10, 0 };
			nanosleep(&forever, NULL);      /* the graphics worker stops the run */
			_exit(5);
		}
		struct timespec t5 = { 0, 5000000L };
		nanosleep(&t5, NULL);
		ariel_stop("a test stop with a buffer held on the CPU\n");
	}
	int st = 0;
	waitpid(p, &st, 0);
	g_wbf->on = 0;
	g_ss->on = 0;
	g_wait_rc = 0;
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/*
 * Fix B (research/teardown-freeze.md, section 6 B): title D's tess3. A graphics buffer whose job never
 * signals (hung on the GPU); the graphics worker's fence wait answers "not signaled", it stops (the
 * stand-in ariel_stop runs on the worker); the settle (100 ms here) leaves the job on the ring; the
 * exit must wait until the fake kernel's timeout signals its fence. delay_ms: the timeout after the
 * stop (0: never); bound_ms: fix B's bound (0: the default 12 s). The child's exit status.
 */
static int stop_kernel_child(unsigned delay_ms, unsigned bound_ms)
{
	const uint32_t gdw = hw_dcb(false, 5);
	g_log[0] = 0;
	memset(g_labels, 0, sizeof g_labels);
	g_wait_rc = 0;
	g_lost_mark = -1;
	memset((void *)g_hang, 0, sizeof *g_hang);
	g_hang->on = 1;
	g_hang->rc = -62;
	g_hang->delay_ns = delay_ms * 1000000ull;
	memset((void *)g_ss, 0, sizeof *g_ss);
	g_ss->on = 1;
	g_ss->settle_ns = 100000000ull;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		freopen("/dev/null", "w", stdout);
		alarm(10);
		if (bound_ms)
			ariel_agc_submit_kernel_wait_bound(bound_ms * 1000000ull);
		struct agc_submit_packet gp = { g_arena + ACB_AT + 200u, gdw, 0, { 0 } };
		sceAgcDriverSubmitDcb(&gp);
		struct timespec forever = { 10, 0 };
		nanosleep(&forever, NULL);      /* the graphics worker stops the run */
		_exit(5);
	}
	int st = 0;
	waitpid(p, &st, 0);
	g_hang->on = 0;
	g_ss->on = 0;
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* fix B: a compute buffer of NOPs at slot 0 (no wait, no cut); its length */
static uint32_t nop_acb(void)
{
	uint32_t *b = g_arena + ACB_AT;
	memset(b, 0, 200 * 4);
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = b;
	c.top = c.cursor_down = b + 200;
	sceAgcCbNop(&c, 8);
	return (uint32_t)(c.cursor_up - b);
}

/* fix B, review 1: a compute submission still in the kernel's hands (200 ms) when the title thread's
 * stop comes (10 ms after it began); the settle (100 ms) ends before the submission returns, so the
 * fence is not yet known when fix B starts. The exit must wait for the submission, then for the fake
 * kernel's timeout (300 ms after the stop). The worker's own stop at -62 waits until the exit. The
 * child's exit status */
static int stop_race_child(void)
{
	const uint32_t dw = nop_acb();
	g_log[0] = 0;
	g_lost_mark = -1;
	for (unsigned i = 0; i < AGC_CQ_END; i++)
		g_cq_hold[i] = 0;
	memset((void *)g_hang, 0, sizeof *g_hang);
	g_hang->on = 1;
	g_hang->rc = -62;
	g_hang->delay_ns = 300000000ull;
	g_hang->cq = 1;
	g_hang->submit_ms = 200;
	g_hang->park = 1;
	g_hang->park_after = 1;
	memset((void *)g_ss, 0, sizeof *g_ss);
	g_ss->on = 1;
	g_ss->settle_ns = 100000000ull;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		freopen("/dev/null", "w", stdout);
		alarm(10);
		struct agc_submit_packet pk = { g_arena + ACB_AT, dw, 0, { 0 } };
		sceAgcDriverSubmitAcb(0x20, &pk);
		struct timespec t10 = { 0, 10000000L };
		nanosleep(&t10, NULL);
		ariel_stop("a test stop with a compute submission in flight\n");
	}
	int st = 0;
	waitpid(p, &st, 0);
	g_hang->on = 0;
	g_ss->on = 0;
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* fix B, review 5: the import trap's and the run's end settle (ariel_agc_submit_settle, a title
 * thread), a compute fence hung until the fake kernel's timeout 300 ms after the submission: the
 * call returns after it (and the 100 ms after a reset), its line printed on stdout (read back from a
 * file). The child's exit status (0 when the call returned) */
static int settle_end_child(void)
{
	const uint32_t dw = nop_acb();
	char path[64];
	snprintf(path, sizeof path, "/tmp/test_agc_submit_settle_%d.txt", (int)getpid());
	g_log[0] = 0;
	g_lost_mark = -1;
	for (unsigned i = 0; i < AGC_CQ_END; i++)
		g_cq_hold[i] = 0;
	memset((void *)g_hang, 0, sizeof *g_hang);
	g_hang->on = 1;
	g_hang->rc = -62;
	g_hang->cq = 1;
	g_hang->park = 1;
	g_hang->park_after = 0;
	memset((void *)g_ss, 0, sizeof *g_ss);
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		if (!freopen(path, "w", stdout))
			_exit(3);
		alarm(10);
		g_hang->tdr_ns = mono_ns() + 300000000ull;
		struct agc_submit_packet pk = { g_arena + ACB_AT, dw, 0, { 0 } };
		sceAgcDriverSubmitAcb(0x20, &pk);
		struct timespec t10 = { 0, 10000000L };
		nanosleep(&t10, NULL);
		uint64_t t0 = mono_ns();
		g_ss->left = ariel_agc_submit_settle(100000000ull);
		g_ss->exit_ns = mono_ns();
		g_ss->ms = (g_ss->exit_ns - t0) / 1e6;
		fflush(stdout);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	g_hang->on = 0;
	FILE *f = fopen(path, "r");
	size_t n = 0;
	if (f) {
		char buf[8192];
		n = fread(buf, 1, sizeof buf - 1, f);
		buf[n] = 0;
		fclose(f);
		const char *l = strstr(buf, "[settle] ");
		snprintf(g_ss->line, sizeof g_ss->line, "%s", l ? l : "");
	}
	unlink(path);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* fix B, re-review (b): two hung jobs, graphics timed out 300 ms after the stop, compute 300 ms
 * later (the second on its ring after the first's reset), fix B's bound 400 ms: the second is
 * answered only because the bound is re-armed after the first. Both workers block in their own
 * fence waits; a title thread stops 20 ms after the submissions. The child's exit status */
static int stop_rearm_child(void)
{
	const uint32_t dw = nop_acb(), gdw = hw_dcb(false, 5);
	g_log[0] = 0;
	memset(g_labels, 0, sizeof g_labels);
	g_wait_rc = 0;
	g_lost_mark = -1;
	for (unsigned i = 0; i < AGC_CQ_END; i++)
		g_cq_hold[i] = 0;
	memset((void *)g_hang, 0, sizeof *g_hang);
	g_hang->on = 1;
	g_hang->rc = -62;
	g_hang->delay_ns = 300000000ull;
	g_hang->cq = 2;
	g_hang->cq_extra_ns = 300000000ull;
	g_hang->honest = 1;
	g_hang->park = 1;
	g_hang->park_after = 1;
	memset((void *)g_ss, 0, sizeof *g_ss);
	g_ss->on = 1;
	g_ss->settle_ns = 100000000ull;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		freopen("/dev/null", "w", stdout);
		alarm(10);
		ariel_agc_submit_kernel_wait_bound(400000000ull);
		struct agc_submit_packet gp = { g_arena + ACB_AT + 200u, gdw, 0, { 0 } };
		sceAgcDriverSubmitDcb(&gp);
		struct agc_submit_packet pk = { g_arena + ACB_AT, dw, 0, { 0 } };
		sceAgcDriverSubmitAcb(0x20, &pk);
		struct timespec t20 = { 0, 20000000L };
		nanosleep(&t20, NULL);
		ariel_stop("a test stop with two jobs hung on the GPU\n");
	}
	int st = 0;
	waitpid(p, &st, 0);
	g_hang->on = 0;
	g_ss->on = 0;
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* fix B, re-review (a): a refused compute submission (its worker stops and waits until the exit)
 * leaves nothing in flight: the run's end settle on a title thread does not wait fix B's bound
 * (400 ms here) for it. The child's exit status (0 when the call returned) */
static int refused_settle_child(void)
{
	const uint32_t dw = nop_acb();
	g_log[0] = 0;
	g_lost_mark = -1;
	for (unsigned i = 0; i < AGC_CQ_END; i++)
		g_cq_hold[i] = 0;
	memset((void *)g_hang, 0, sizeof *g_hang);
	g_hang->on = 1;
	g_hang->cq = 1;
	g_hang->refuse = 1;
	g_hang->park = 1;
	g_hang->park_after = 0;
	memset((void *)g_ss, 0, sizeof *g_ss);
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		freopen("/dev/null", "w", stdout);
		alarm(10);
		ariel_agc_submit_kernel_wait_bound(400000000ull);
		struct agc_submit_packet pk = { g_arena + ACB_AT, dw, 0, { 0 } };
		sceAgcDriverSubmitAcb(0x20, &pk);
		struct timespec t20 = { 0, 20000000L };
		nanosleep(&t20, NULL);
		uint64_t t0 = mono_ns();
		g_ss->left = ariel_agc_submit_settle(100000000ull);
		g_ss->ms = (mono_ns() - t0) / 1e6;
		g_ss->called = g_hang->stops;
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	g_hang->on = 0;
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void stop_kernel_tests(void)
{
	char what[1400];
	expect("stop settle: kernel: a job hung on the GPU, the stop's exit", stop_kernel_child(300, 0), 7);
	snprintf(what, sizeof what, "stop settle: kernel: the exit came after the kernel's timeout signaled the hung "
		 "job's fence (%d answer(s), the exit %.1f ms after the timeout)", g_hang->answered,
		 ((double)g_ss->exit_ns - (double)g_hang->tdr_ns) / 1e6);
	check_log(what, g_ss->called && g_hang->answered >= 1 && g_hang->tdr_ns && g_ss->exit_ns >= g_hang->tdr_ns &&
		  g_ss->exit_ns < g_hang->tdr_ns + 500000000ull, g_ss->line);
	snprintf(what, sizeof what, "stop settle: kernel: its line names the wait, the job and -62 (%.1f ms; %.*s)",
		 g_ss->ms, (int)strcspn(strchr(g_ss->line, '\n') ? strchr(g_ss->line, '\n') + 1 : g_ss->line, "\n"),
		 strchr(g_ss->line, '\n') ? strchr(g_ss->line, '\n') + 1 : g_ss->line);
	check_log(what, strstr(g_ss->line, "\n[settle] the exit waited ") &&
		  strstr(g_ss->line, "ms for the kernel's job timeout (bound 12000 ms: amdgpu's 10 s lockup timeout + 2 s)") &&
		  strstr(g_ss->line, " graphics queue #") &&
		  strstr(g_ss->line, " (fence 42) timed out by the kernel (-62 ETIME) after ") &&
		  strstr(g_ss->line, "; every fence signaled\n") && g_ss->ms >= 290.0 && g_ss->ms < 2000.0, g_ss->line);

	expect("stop settle: kernel: a job that never signals, the stop's exit", stop_kernel_child(0, 400), 7);
	snprintf(what, sizeof what, "stop settle: kernel: a fence that never signals ends the wait at the bound, the exit "
		 "regardless (%.1f ms: the settle's at most 100 + the bound's 400)", g_ss->ms);
	check_log(what, g_ss->called && !g_hang->answered && g_ss->ms >= 399.0 && g_ss->ms < 1500.0 &&
		  strstr(g_ss->line, "\n[settle] the exit waited 40") &&
		  strstr(g_ss->line, " (fence 42) still unsignaled at the bound;") &&
		  strstr(g_ss->line, "(bound 400 ms: ") &&
		  strstr(g_ss->line, " the bound passed: the exit regardless\n"), g_ss->line);

	expect("stop settle: kernel: a submission in flight at the stop, the stop's exit", stop_race_child(), 7);
	snprintf(what, sizeof what, "stop settle: kernel: a compute submission in flight at the stop is waited for, then "
		 "its fence until the kernel's timeout (%d answer(s), the exit %.1f ms after the timeout)", g_hang->answered,
		 ((double)g_ss->exit_ns - (double)g_hang->tdr_ns) / 1e6);
	check_log(what, g_ss->called && g_hang->answered >= 1 && g_hang->tdr_ns && g_ss->exit_ns >= g_hang->tdr_ns &&
		  strstr(g_ss->line, " queue 0x20 #") && strstr(g_ss->line, " timed out by the kernel (-62 ETIME) after "),
		  g_ss->line);

	expect("stop settle: kernel: the run's end settle with a compute job hung, the call returns", settle_end_child(), 0);
	snprintf(what, sizeof what, "stop settle: kernel: the run's end / import trap settle waits for the kernel's timeout "
		 "of a compute fence, then 100 ms (%.1f ms, %.1f ms after the timeout)", g_ss->ms,
		 ((double)g_ss->exit_ns - (double)g_hang->tdr_ns) / 1e6);
	check_log(what, g_hang->tdr_ns && g_ss->exit_ns >= g_hang->tdr_ns + 100000000ull && g_ss->ms < 2000.0 &&
		  strstr(g_ss->line, "[settle] the exit waited ") && strstr(g_ss->line, " queue 0x20 #") &&
		  strstr(g_ss->line, " timed out by the kernel (-62 ETIME) after ") &&
		  strstr(g_ss->line, ", then 100 ms for the reset's end:"), g_ss->line);

	expect("stop settle: kernel: two jobs hung on the GPU, the stop's exit", stop_rearm_child(), 7);
	snprintf(what, sizeof what, "stop settle: kernel: a second hung job, timed out after the first one's reset, is "
		 "waited for (the bound re-armed once; the exit %.1f ms after the first timeout)",
		 ((double)g_ss->exit_ns - (double)g_hang->tdr_ns) / 1e6);
	check_log(what, g_ss->called && g_hang->tdr_ns && g_ss->exit_ns >= g_hang->tdr_ns + 300000000ull &&
		  strstr(g_ss->line, "re-armed once after a reset") && strstr(g_ss->line, " graphics queue #") &&
		  strstr(g_ss->line, " queue 0x20 #") && !strstr(g_ss->line, "still unsignaled") &&
		  strstr(g_ss->line, "; every fence signaled\n"), g_ss->line);

	expect("stop settle: kernel: a refused submission, the run's end settle returns", refused_settle_child(), 0);
	snprintf(what, sizeof what, "stop settle: kernel: a refused submission leaves nothing in flight, the run's end "
		 "settle does not wait the bound for it (%.1f ms, %d stop(s))", g_ss->ms, (int)g_ss->called);
	check_log(what, g_ss->called >= 1 && g_ss->ms >= 99.0 && g_ss->ms < 300.0, "");
}

static void stop_settle_tests(void)
{
	char what[640];
	expect("stop settle: a title thread's stop, the stop's exit", stop_settle_child(false), 7);
	snprintf(what, sizeof what, "stop settle: a title thread's stop: the held buffer was handed over and carried out "
		 "before the exit (%.*s)", (int)strcspn(g_ss->line, "\n"), g_ss->line);
	check_log(what, g_ss->called && g_ss->passed && g_ss->left == 0u, g_log);
	snprintf(what, sizeof what, "stop settle: a title thread's stop: its line counts it, none left, well inside the "
		 "bound (%.1f ms)", g_ss->ms);
	check_log(what, strstr(g_ss->line, "[settle] GPU queues settled in ") &&
		  strstr(g_ss->line, ": 1 buffer(s) finished, 0 left\n") && !strstr(g_ss->line, "own") &&
		  g_ss->ms < 1000.0, g_ss->line);
	/* fix B's fast path: every fence seen signaled, no wait for the kernel, no line of it */
	check_log("stop settle: a title thread's stop: no wait for the kernel (nothing on a ring), one line only",
		  !strstr(g_ss->line, "job timeout") && strchr(g_ss->line, '\n') == g_ss->line + strlen(g_ss->line) - 1,
		  g_ss->line);

	expect("stop settle: the graphics worker's stop, the stop's exit", stop_settle_child(true), 7);
	snprintf(what, sizeof what, "stop settle: the graphics worker's stop: the other queue's held buffer carried out "
		 "before the exit (%.*s)", (int)strcspn(g_ss->line, "\n"), g_ss->line);
	check_log(what, g_ss->called && g_ss->passed && strstr(g_log, "STOP sceAgcDriverSubmitDcb") != NULL, g_log);
	snprintf(what, sizeof what, "stop settle: the graphics worker's stop: its own queue not waited for, counted apart, "
		 "well inside the bound (%.1f ms)", g_ss->ms);
	check_log(what, g_ss->left == 1u && strstr(g_ss->line, ": 1 buffer(s) finished, 0 left; 1 on this thread's own "
		  "graphics queue, not carried out") && g_ss->ms < 1000.0, g_ss->line);
	pthread_mutex_lock(&g_loglock);
	unsigned waits = count_of(g_log, "W42 ");
	pthread_mutex_unlock(&g_loglock);
	snprintf(what, sizeof what, "stop settle: the graphics worker's stop: its own last submission's fence waited for "
		 "again after the other queue emptied (%u fence waits)", waits);
	check_log(what, waits == 2u && strstr(g_ss->line, "its last submission's fence wait failed (-5)"), g_ss->line);

	/* S1 of the review: a buffer handed over while the settle runs opens its gates before its
	 * submission (the process is marked ending), so its rendering wait for a display buffer that
	 * never leaves the screen does not hold it, and it finishes; before, the worker held it 2 s
	 * and stopped (the 2026-11-09 shape: a process exiting with the CP at a gate) */
	{
		uint32_t *w = g_arena + 3600;
		struct cb c;
		memset(&c, 0, sizeof c);
		c.bottom = c.cursor_up = w;
		c.top = c.cursor_down = w + 64;
		sceAgcCbNop(&c, 4);
		sceAgcDcbWaitUntilSafeForRendering(&c, 1, 2);
		sceAgcCbNop(&c, 4);
		uint32_t wdw = (uint32_t)(c.cursor_up - w);
		g_log[0] = 0;
		memset(g_labels, 0, sizeof g_labels);
		g_wait_rc = 0;
		g_lost_mark = -1;
		g_busy_polls = -1;
		memset((void *)g_ss, 0, sizeof *g_ss);
		g_ss->on = 1;
		fflush(stdout);
		pid_t p = fork();
		if (p == 0) {
			freopen("/dev/null", "w", stdout);
			alarm(10);
			struct agc_submit_packet pk = { w, wdw, 0, { 0 } };
			sceAgcDriverSubmitDcb(&pk);
			struct timespec t5 = { 0, 5000000L };
			nanosleep(&t5, NULL);
			ariel_stop("a test stop with a buffer at a rendering wait\n");
		}
		int st = 0, rc = -1;
		if (p > 0 && waitpid(p, &st, 0) == p)
			rc = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
		g_busy_polls = 0;
		g_ss->on = 0;
		expect("stop settle: a buffer at a rendering wait, the stop's exit", rc, 7);
		snprintf(what, sizeof what, "stop settle: a buffer at a rendering wait: its gate opened, carried out within "
			 "the settle, no stop of its own (%.1f ms, %.*s)", g_ss->ms, (int)strcspn(g_ss->line, "\n"),
			 g_ss->line);
		check_log(what, g_ss->called && g_ss->left == 0u && g_ss->ms < 1000.0 && strstr(g_log, "O0 ") &&
			  strstr(g_log, "W42 ") && !strstr(g_log, "STOP sceAgcDriverSubmitDcb") &&
			  strstr(g_ss->line, ": 1 buffer(s) finished, 0 left\n"), g_log);
	}
	printf("[agcsubmit] stop settle (fix A): a stop hands a held buffer over and lets it finish before the exit; a "
	       "worker's stop does not carry out its own queue but waits for its last submission; a buffer at a "
	       "rendering wait is not held\n");
}

/*
 * The end-of-submission event (research/libSceAgcDriver-spec/end-of-submission.md): title E's
 * shape, a graphics buffer that ends with a WRITE_DATA of 1 to a 64-bit label (2 dwords, write confirm) and asks for
 * no interrupt, waited for with no timeout on an eq registered with id 0 (the queue-0 event,
 * test_agc_driver). Each buffer handed over raises queue 0's event once, context 0, after its
 * fence (W42 in the log); two buffers raise two, each after its own fence. Control:
 * AGC_EOS_MUTATION=1 (test_agc_submit_m2) leaves the event out, and these checks fail.
 */
static int eos_child(unsigned times)
{
	memset(g_arena + JP, 0, (4096u - JP) * 4u);
	uint32_t *P = g_arena + JP;
	volatile uint64_t *label = (volatile uint64_t *)(void *)(g_arena + JP + 256u);
	struct cb p;
	cb_at(&p, P, 128);
	sceAgcCbNop(&p, 4);
	static const uint32_t one[2] = { 1, 0 };
	sceAgcDcbWriteData(&p, 4, 0, (uint64_t)(uintptr_t)label, one, 2, 0, 1);
	uint32_t pdw = (uint32_t)(p.cursor_up - P);
	g_log[0] = 0;
	memset(g_labels, 0, sizeof g_labels);
	g_wait_rc = 0;
	g_lost_mark = -1;
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		freopen("/dev/null", "w", stdout);
		struct agc_submit_packet pk = { P, pdw, 0, { 0 } };
		for (unsigned i = 0; i < times; i++)
			sceAgcDriverSubmitDcb(&pk);
		ariel_agc_submit_drain();
		_exit(0);
	}
	int st = 0;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/*
 * INT_SEL 3 (SEND_DATA_AND_WRITE_CONFIRM: mesa sid.h EOP_INT_SEL_SEND_DATA_AFTER_WR_CONFIRM, RADV's
 * radv_write_timestamp; sdk/include/ariel/cmdbuf.h RELEASE_MEM_INT_SEL_DATA_CONFIRM) writes its data
 * and sends no interrupt. A buffer ending with one (64-bit 1 to a label, context 0x77) is no cut:
 * one IB, the label written (the fake GPU writes the release's data; the child exits 3 if not),
 * only the end event. Control: AGC_ISEL3_MUTATION=1 (test_agc_submit_m3) takes INT_SEL 3 as an
 * interrupt again, and both INT_SEL 3 checks fail.
 */
static uint32_t g_isel3_dw;
static int isel3_child(void)
{
	memset(g_arena + JP, 0, (4096u - JP) * 4u);
	uint32_t *P = g_arena + JP;
	volatile uint64_t *label = (volatile uint64_t *)(void *)(g_arena + JP + 256u);
	struct cb p;
	cb_at(&p, P, 128);
	sceAgcCbNop(&p, 4);
	sceAgcCbReleaseMem(&p, 0x28, 0, 1, 0, label, 2, 1, 0, 1, 3, 0x77);
	g_isel3_dw = (uint32_t)(p.cursor_up - P);
	g_log[0] = 0;
	memset(g_labels, 0, sizeof g_labels);
	g_wait_rc = 0;
	g_lost_mark = -1;
	fflush(stdout);
	pid_t pid = fork();
	if (pid == 0) {
		freopen("/dev/null", "w", stdout);
		g_fake_writes = true;
		struct agc_submit_packet pk = { P, g_isel3_dw, 0, { 0 } };
		sceAgcDriverSubmitDcb(&pk);
		ariel_agc_submit_drain();
		_exit(*label == 1u ? 0 : 3);
	}
	int st = 0;
	waitpid(pid, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static void end_of_submission(void)
{
	char want[256];
	int rc = eos_child(1);
	snprintf(want, sizeof want, "P R%u+10 | W42 E0 ", JP);
	check_log("end of submission: a buffer with no interrupt release raises queue 0's event once, context 0, "
		  "after its fence", rc == 0 && !strcmp(g_log, want) && count_of(g_log, "E0 ") == 1, g_log);
	rc = eos_child(2);
	snprintf(want, sizeof want, "P R%u+10 | W42 E0 P R%u+10 | W42 E0 ", JP, JP);
	check_log("end of submission: two buffers, two events, each after its own fence",
		  rc == 0 && !strcmp(g_log, want) && count_of(g_log, "E0 ") == 2, g_log);
	rc = isel3_child();
	snprintf(want, sizeof want, "P R%u+%u | W42 E0 ", JP, g_isel3_dw);
	check_log("INT_SEL 3: a buffer ending with a RELEASE_MEM INT_SEL 3 (send data after the write "
		  "confirm) writes its label and raises only the end event, context 0, no cut",
		  rc == 0 && !strcmp(g_log, want) && count_of(g_log, "E0 ") == 1, g_log);
	check_log("INT_SEL 3: the release raises no event with its context (0x77)",
		  strstr(g_log, "I0,0x77 ") == NULL && count_of(g_log, "I0,") == 0, g_log);
}

/*
 * The mark of the flexible-memory quarantine (agc_private.h, ariel_agc_submit_mark and
 * ariel_agc_submit_finished; kernel_direct.c removes a flexible mapping's host pages only once the
 * buffers handed over before the removal have finished). In a child against the fake GPU: graphics
 * idle and one buffer held on compute queue 0x3d; then released; then a mark with nothing pending
 * and a first buffer on queue 0x40, a queue not used before that mark. The child's answers as bits
 * of its exit status (MK_*), 0xff when it could not run.
 * AGC_MARK_MUTATION=1 (test_agc_submit_m4) judges only the graphics queue: the two "not finished"
 * checks fail.
 */
enum { MK_PENDING = 1, MK_FINISHED_HELD = 2, MK_FINISHED_DONE = 4, MK_PENDING_IDLE = 8,
       MK_FINISHED_NEWQ = 16, MK_PENDING_NEWQ = 32, MK_FINISHED_NEWQ_OWN = 64 };
static int mark_child(void)
{
	uint32_t dw = build_acb(0, 0x11, 0);
	g_arena[ACB_DATA] = 1;          /* as cq_child: the four waits' label */
	g_log[0] = 0;
	memset(g_labels, 0, sizeof g_labels);
	g_wait_rc = 0;
	g_lost_mark = -1;
	for (unsigned q = 0; q < AGC_CQ_END; q++)
		g_cq_hold[q] = 0;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		freopen("/dev/null", "w", stdout);
		struct agc_submit_packet k = { g_arena + ACB_AT, dw, 0, { 0 } };
		struct agc_mark m, m2, m3;
		int r = 0;
		g_cq_hold[0x3d] = 1;
		sceAgcDriverSubmitAcb(0x3d, &k);
		r |= ariel_agc_submit_mark(&m) ? MK_PENDING : 0;
		r |= ariel_agc_submit_finished(&m) ? MK_FINISHED_HELD : 0;
		g_cq_hold[0x3d] = 0;
		ariel_agc_submit_drain();
		r |= ariel_agc_submit_finished(&m) ? MK_FINISHED_DONE : 0;
		r |= ariel_agc_submit_mark(&m2) ? MK_PENDING_IDLE : 0;
		g_cq_hold[0x40] = 1;
		sceAgcDriverSubmitAcb(0x40, &k);
		r |= ariel_agc_submit_finished(&m2) ? MK_FINISHED_NEWQ : 0;
		r |= ariel_agc_submit_mark(&m3) ? MK_PENDING_NEWQ : 0;
		r |= ariel_agc_submit_finished(&m3) ? MK_FINISHED_NEWQ_OWN : 0;
		g_cq_hold[0x40] = 0;
		ariel_agc_submit_drain();
		fflush(stdout);
		_exit(r);
	}
	int st = 0;
	if (p < 0 || waitpid(p, &st, 0) != p || !WIFEXITED(st))
		return 0xff;
	return WEXITSTATUS(st);
}

static void submit_mark(void)
{
	int r = mark_child();
	check_log("mark: graphics idle, a buffer held on compute queue 0x3d: the mark says pending",
		  r != 0xff && (r & MK_PENDING), g_log);
	check_log("mark: graphics idle, a buffer held on compute queue 0x3d: not finished",
		  r != 0xff && !(r & MK_FINISHED_HELD), g_log);
	check_log("mark: once queue 0x3d's buffer is done: finished", r != 0xff && (r & MK_FINISHED_DONE), g_log);
	check_log("mark: with every buffer done, a new mark says nothing pending", r != 0xff && !(r & MK_PENDING_IDLE),
		  g_log);
	check_log("mark: a buffer held on queue 0x40, first used after the mark, counts as done: finished",
		  r != 0xff && (r & MK_FINISHED_NEWQ), g_log);
	check_log("mark: a mark taken after it says pending", r != 0xff && (r & MK_PENDING_NEWQ), g_log);
	check_log("mark: and against that mark queue 0x40's held buffer is not finished",
		  r != 0xff && !(r & MK_FINISHED_NEWQ_OWN), g_log);
}

/* peek (B1 gap, the reports; libs/mem_peek.h): a value read for a stop's or a fence's report is the
 * value on a mapped page, the value too on a page reserved again PROT_NONE (/proc/self/mem reads with
 * FOLL_FORCE), and "not readable" (EIO) on an unmapped one, never a fault. Each read in a child:
 * AGC_PEEK_MUTATION 1 (the direct read the reports used) dies there, and the two checks of a page
 * gone fail (test_agc_submit_m17). A label in an amdgpu BO mapping: system/test_direct.c, board */
static int peek_child(uint64_t va, unsigned bytes, uint64_t *v)
{
	int fd[2];
	if (pipe(fd))
		return -2;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		uint64_t x = 0;
		int ok = ariel_mem_peek(va, bytes, &x);
		if (!ok)
			x = (uint64_t)errno;
		if (write(fd[1], &ok, sizeof ok) != sizeof ok || write(fd[1], &x, sizeof x) != sizeof x)
			_exit(3);
		_exit(0);
	}
	close(fd[1]);
	int ok = -1, st = 0;
	uint64_t x = 0;
	if (read(fd[0], &ok, sizeof ok) != sizeof ok || read(fd[0], &x, sizeof x) != sizeof x)
		ok = -1;
	close(fd[0]);
	waitpid(p, &st, 0);
	if (!WIFEXITED(st) || WEXITSTATUS(st))
		return -1;
	*v = x;
	return ok;
}

/* ariel_mem_read (a record in one read) in a child, as peek_child: 1 and the bytes in dst, 0 and
 * errno in *err, -1 when the child died (the mutant's direct read faults) */
static int peek_read_child(uint64_t va, void *dst, size_t n, int *err)
{
	uint8_t x[64];
	int fd[2];
	if (n > sizeof x || pipe(fd))
		return -2;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		memset(x, 0, sizeof x);
		int ok = ariel_mem_read(va, x, n), e = ok ? 0 : errno;
		if (write(fd[1], &ok, sizeof ok) != sizeof ok || write(fd[1], &e, sizeof e) != sizeof e ||
		    write(fd[1], x, n) != (ssize_t)n)
			_exit(3);
		_exit(0);
	}
	close(fd[1]);
	int ok = -1, e = 0, st = 0;
	if (read(fd[0], &ok, sizeof ok) != sizeof ok || read(fd[0], &e, sizeof e) != sizeof e ||
	    read(fd[0], x, n) != (ssize_t)n)
		ok = -1;
	close(fd[0]);
	waitpid(p, &st, 0);
	if (!WIFEXITED(st) || WEXITSTATUS(st))
		return -1;
	memcpy(dst, x, n);
	*err = e;
	return ok;
}

/* ariel_mem_read of a range that ends in an unmapped page: /proc/self/mem copies the mapped part
 * and stops (linux v6.18 fs/proc/base.c mem_rw: a short count once something was copied), which
 * the read answers false with EIO, no fault; the control reads the same 16 bytes across two mapped
 * pages. AGC_PEEK_MUTATION 1 (a memcpy) dies there: the "peek:" check fails (test_agc_submit_m17) */
static void peek_read_checks(void)
{
	uint8_t *pg = mmap(NULL, 2 * 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (pg == MAP_FAILED) {
		expect("peek: two pages for the record", 0, 1);
		return;
	}
	static const uint32_t k_rec[4] = { 36, 2, 6, 0xfffffffdu };
	memcpy(pg + 4096 - 8, k_rec, sizeof k_rec);
	const uint64_t at = (uint64_t)(uintptr_t)(pg + 4096 - 8);
	uint32_t got[4] = { 0 };
	int err = 0;
	expect("peek control: a record across two mapped pages, read in one",
	       peek_read_child(at, got, sizeof got, &err) == 1 && !memcmp(got, k_rec, sizeof k_rec), 1);
	munmap(pg + 4096, 4096);
	err = 0;
	expect("peek: a record ending in an unmapped page is a short read (false, EIO), no fault",
	       peek_read_child(at, got, sizeof got, &err) == 0 && err == EIO, 1);
	munmap(pg, 4096);
}

static void peek_checks(void)
{
	uint8_t *pg = mmap(NULL, 2 * 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (pg == MAP_FAILED) {
		expect("peek: two pages", 0, 1);
		return;
	}
	*(uint64_t *)pg = 0x1122334455667788ull;
	*(uint64_t *)(pg + 4096) = 7;
	uint64_t v = 0;
	const uint64_t a = (uint64_t)(uintptr_t)pg, b = a + 4096;
	expect("peek control: a mapped label, 8 bytes", peek_child(a, 8, &v) == 1 && v == 0x1122334455667788ull, 1);
	expect("peek control: a mapped label, 4 bytes", peek_child(a, 4, &v) == 1 && v == 0x55667788u, 1);
	mprotect(pg + 4096, 4096, PROT_NONE);
	expect("peek: a page made PROT_NONE reads its value, no fault", peek_child(b, 8, &v) == 1 && v == 7, 1);
	munmap(pg, 4096);
	expect("peek: an unmapped page is not readable (EIO), no fault", peek_child(a, 8, &v) == 0 && v == EIO, 1);
	munmap(pg + 4096, 4096);
}

/*
 * The stop dump (libs/agc_dump.c ariel_agc_stop_dump): a graphics buffer whose cut is never reached
 * (the 2 s cut stop) points SPI_SHADER_PGM_LO_PS / _HI at a program in the arena (s_endpgm at its
 * sixth word, words after it), draws, calls a jump target (INDIRECT_BUFFER, CHAIN clear) that
 * chains through nine more (CHAIN set) to a last one holding a draw (ten levels: chains are not
 * nested calls), then three times loads the same uconfig array and draws. The stop writes, before
 * the stop itself, into a new folder under the folder the test names (ariel_agc_stop_dump_where;
 * no environment variable): stop.txt naming the stopped buffer and the files; dcb-<n>.bin with the
 * buffer's bytes; the first target and the last chained one with their bytes and ib lines in
 * dcb-<n>.txt; the program to its s_endpgm; the array once (three load lines, one file); files
 * 0600 (not controlled). With the arena's last page (the program and the targets) unmapped after
 * the hand-over, the dump finishes and says what was not readable. With a symbolic link on the
 * folder's path nothing is made through it and the fallback folder is used. Controls:
 * test_agc_submit_m29 (AGC_STOPDUMP_MUTATION 1) writes no jump target; m30 (2) reads the title's
 * memory directly and dies by SIGSEGV on the unmapped page; m31 (3) follows links. The time bound's
 * cut and two stops at once: sd_late_test and sd_two_test below (controls m33, m34).
 */
#define SDT_TARGET 3100u                /* the ten targets, 8 dwords apart */
#define SDT_CHAINS 9u
#define SDT_PROG   3584u                /* byte 14336 of the 16 KiB-aligned arena: 256-byte aligned */
#define SDT_PAIRS  2048u
static uint64_t sdt_target(unsigned k)
{
	return (uint64_t)(uintptr_t)(g_arena + SDT_TARGET + 8u * k);
}
/* the child's exit status, or -100 - the signal that ended it */
static int sd_child(const char *base, const char *fallback, bool unmap, uint32_t *n_out, char *text, size_t size)
{
	uint32_t *b = g_arena + FS_BUF, n = 0;
	memset(g_arena, 0, sizeof g_arena);
	uint64_t prog = (uint64_t)(uintptr_t)(g_arena + SDT_PROG);
	for (unsigned k = 0; k < 5; k++)
		g_arena[SDT_PROG + k] = 0xbf800000u;            /* s_nop 0 */
	g_arena[SDT_PROG + 5] = 0xbf810000u;                    /* s_endpgm */
	for (unsigned k = 6; k < 64; k++)
		g_arena[SDT_PROG + k] = 0x12345600u + k;        /* past the end: not the program's */
	for (unsigned k = 0; k < SDT_CHAINS; k++) {             /* target k chains to k + 1 */
		uint32_t *t = g_arena + SDT_TARGET + 8u * k;
		uint64_t next = sdt_target(k + 1);
		t[0] = 0xc0023f00u, t[1] = (uint32_t)next, t[2] = (uint32_t)(next >> 32);
		t[3] = 1u << 20 | (k + 1 < SDT_CHAINS ? 4u : 3u);
	}
	uint32_t *last = g_arena + SDT_TARGET + 8u * SDT_CHAINS;
	last[0] = 0xc0012d00u, last[1] = 4, last[2] = 2;        /* DRAW_INDEX_AUTO */
	b[n++] = 0xc0027600u, b[n++] = 0x8u, b[n++] = (uint32_t)(prog >> 8), b[n++] = (uint32_t)(prog >> 40);
	b[n++] = 0xc0012d00u, b[n++] = 3, b[n++] = 2;           /* DRAW_INDEX_AUTO */
	b[n++] = 0xc0023f00u, b[n++] = (uint32_t)sdt_target(0), b[n++] = (uint32_t)(sdt_target(0) >> 32), b[n++] = 4u;
	struct pair *uc = (struct pair *)(void *)(g_arena + SDT_PAIRS);
	uc[0] = (struct pair){ 0x25b, 0x8040 }, uc[1] = (struct pair){ 0x262, 0 };
	uc[2] = (struct pair){ 0x242, 4 }, uc[3] = (struct pair){ 0x248, 0xeee00000u };
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = b + n;
	c.top = c.cursor_down = b + n + 96;
	for (unsigned k = 0; k < 3; k++) {
		sceAgcDcbSetUcRegistersIndirect(&c, uc, 4);
		uint32_t *d = c.cursor_up;
		d[0] = 0xc0012d00u, d[1] = 3, d[2] = 2;
		c.cursor_up += 3;
	}
	sceAgcCbReleaseMem(&c, 0x28, 0, 1, 3, g_arena + 2084, 2, 0, 0, 1, 2, 0x1234567);
	n = (uint32_t)(c.cursor_up - b);
	*n_out = n;
	char out[] = "/tmp/test_agc_submit_sd_XXXXXX";
	int fd = mkstemp(out);
	if (fd < 0)
		return -2;
	close(fd);
	g_log[0] = 0;
	memset(g_labels, 0, sizeof g_labels);
	g_wait_rc = 0;
	g_lost_mark = 0;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		if (!freopen(out, "w", stdout))
			_exit(3);
		alarm(30);
		ariel_agc_stop_dump_where(base, fallback);
		ariel_agc_stop_dump_bound(20000000000ull);     /* the files judged here, not a loaded host's fsync */
		struct agc_submit_packet pk = { b, n, 0, { 0 } };
		sceAgcDriverSubmitDcb(&pk);
		if (unmap) {    /* after the hand-over (the walk and the fake GPU have read it), before the stop */
			struct timespec ts = { 0, 300000000 };
			nanosleep(&ts, NULL);
			if (munmap(g_arena + 3072, 4096))
				_exit(4);
		}
		ariel_agc_submit_drain();
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	g_lost_mark = -1;
	FILE *f = fopen(out, "r");
	size_t got = f ? fread(text, 1, size - 1, f) : 0;
	text[got] = 0;
	if (f)
		fclose(f);
	unlink(out);
	return WIFEXITED(st) ? WEXITSTATUS(st) : WIFSIGNALED(st) ? -100 - WTERMSIG(st) : -1;
}

/* the one folder made in `in` (its path in out): 0, or -1 when there is not exactly one */
static int sd_only_dir(const char *in, char *out, size_t n)
{
	DIR *d = opendir(in);
	int found = 0;
	for (struct dirent *e; d && (e = readdir(d));)
		if (e->d_name[0] != '.') {
			found++;
			snprintf(out, n, "%s/%s", in, e->d_name);
		}
	if (d)
		closedir(d);
	return found == 1 ? 0 : -1;
}

/* the file's bytes equal `want` and its mode is 0600 */
static bool sd_same(const char *dir, const char *name, const void *want, size_t bytes)
{
	char path[640];
	snprintf(path, sizeof path, "%s/%s", dir, name);
	struct stat st;
	if (lstat(path, &st) || !S_ISREG(st.st_mode) || (st.st_mode & 0777) != 0600 || (size_t)st.st_size != bytes)
		return false;
	static char got[16384];
	FILE *f = fopen(path, "rb");
	size_t r = f && bytes <= sizeof got ? fread(got, 1, bytes, f) : 0;
	if (f)
		fclose(f);
	return r == bytes && !memcmp(got, want, bytes);
}

/* stop.txt's text: its second line is `line2` exactly (the commits, build_stamp.h) and its third the
 * "pid ..." line; the same judge runs on a stop.txt without the line as its control */
static bool sd_line2_is(const char *text, const char *line2)
{
	const char *a = strchr(text, '\n');
	if (!a)
		return false;
	a++;
	const char *e = strchr(a, '\n');
	return e && (size_t)(e - a) == strlen(line2) && !memcmp(a, line2, strlen(line2)) && !strncmp(e + 1, "pid ", 4);
}

/* how many times `what` is in the file */
static unsigned sd_file_count(const char *dir, const char *name, const char *what)
{
	char path[640];
	static char text[16384];
	snprintf(path, sizeof path, "%s/%s", dir, name);
	FILE *f = fopen(path, "r");
	size_t r = f ? fread(text, 1, sizeof text - 1, f) : 0;
	text[r] = 0;
	if (f)
		fclose(f);
	return count_of(text, what);
}
static bool sd_file_has(const char *dir, const char *name, const char *what)
{
	return sd_file_count(dir, name, what) > 0;
}

/* the test's folder removed: each entry, a link removed itself (never followed) */
static void sd_remove(const char *path)
{
	struct stat st;
	if (lstat(path, &st))
		return;
	if (S_ISDIR(st.st_mode)) {
		DIR *d = opendir(path);
		for (struct dirent *e; d && (e = readdir(d));) {
			if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
				continue;
			char sub[768];
			snprintf(sub, sizeof sub, "%s/%s", path, e->d_name);
			sd_remove(sub);
		}
		if (d)
			closedir(d);
		rmdir(path);
	} else
		unlink(path);
}

/*
 * The stop dump's test hook (agc_private.h ariel_agc_stop_dump_hook), in the forked children below:
 * at a chunk of a file longer than one chunk (1 MiB), once its first chunk is written, the time
 * bound becomes 1 ns, so the bound has passed before the next chunk without any wait (sd_late);
 * at a dump's start it holds the dump until the test lets it go; a second stop's poll is counted.
 */
#define SDL_DW   (5u * 65536u)          /* the large jump target: 1.25 MiB, 20 NOPs of 16384 dwords */
static volatile int g_sd_late_on, g_sd_hold_on, g_sd_held, g_sd_release, g_sd_polls, g_sd_files_left;
static void sd_test_hook(int point, size_t done, size_t n)
{
	/* sd_window_test: the bound passes once that many files are written (each one chunk) */
	if (point == AGC_SD_HOOK_CHUNK && g_sd_files_left > 0 && done == n && !--g_sd_files_left)
		ariel_agc_stop_dump_bound(1);
	if (point == AGC_SD_HOOK_CHUNK && g_sd_late_on && n > (1u << 20) && done < n)
		ariel_agc_stop_dump_bound(1);
	else if (point == AGC_SD_HOOK_HOLD && g_sd_hold_on) {
		__atomic_store_n(&g_sd_held, 1, __ATOMIC_SEQ_CST);
		for (unsigned k = 0; k < 10000 && !__atomic_load_n(&g_sd_release, __ATOMIC_SEQ_CST); k++) {
			struct timespec ts = { 0, 1000000 };
			nanosleep(&ts, NULL);
		}
	} else if (point == AGC_SD_HOOK_WAIT)
		__atomic_add_fetch(&g_sd_polls, 1, __ATOMIC_SEQ_CST);
	else if (point == AGC_SD_HOOK_SYNC)     /* a line in the child's output (the stop ends it) */
		printf("[sdsync] %s\n", n ? "window syncfs" : "chunk fsync");
}

/*
 * The time bound passed while a file is being written (agc_dump.c put(), `late`): a graphics
 * buffer calls a 1.25 MiB jump target of NOPs (in memory the walk takes as GPU-visible, g_gone_lo/hi)
 * and never reaches its cut (the 2 s cut stop); the hook sets the bound to 1 ns after the target
 * file's first 1 MiB chunk. The file is kept at 1 MiB with the bytes of the target's first MiB,
 * stop.txt names it with 1048576 bytes and says the skip. Control: test_agc_submit_m33
 * (AGC_STOPDUMP_MUTATION 5, the bound not looked at between chunks) writes the whole file, no skip.
 */
static int sd_late_child(const char *base, uint64_t *target_out, uint32_t **mem_out, char *text, size_t size)
{
	uint32_t *t = mmap(NULL, (size_t)SDL_DW * 4u, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (t == MAP_FAILED)
		return -3;
	for (uint32_t k = 0; k < SDL_DW; k++)
		t[k] = k % 16384u ? 0x5d000000u + k : 0xfffe1000u;      /* NOP, 0x3ffe + 2 = 16384 dwords */
	*target_out = (uint64_t)(uintptr_t)t, *mem_out = t;
	uint32_t *b = g_arena + FS_BUF, n = 0;
	memset(g_arena, 0, sizeof g_arena);
	b[n++] = 0xc0023f00u, b[n++] = (uint32_t)*target_out, b[n++] = (uint32_t)(*target_out >> 32), b[n++] = SDL_DW;
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = b + n;
	c.top = c.cursor_down = b + n + 32;
	sceAgcCbReleaseMem(&c, 0x28, 0, 1, 3, g_arena + 2084, 2, 0, 0, 1, 2, 0x1234567);
	n = (uint32_t)(c.cursor_up - b);
	char out[] = "/tmp/test_agc_submit_sdl_XXXXXX";
	int fd = mkstemp(out);
	if (fd < 0)
		return -2;
	close(fd);
	g_log[0] = 0;
	memset(g_labels, 0, sizeof g_labels);
	g_wait_rc = 0;
	g_lost_mark = 0;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		if (!freopen(out, "w", stdout))
			_exit(3);
		alarm(30);
		g_gone_lo = *target_out, g_gone_hi = *target_out + (uint64_t)SDL_DW * 4u;
		ariel_agc_stop_dump_where(base, base);
		ariel_agc_stop_dump_bound(20000000000ull);
		g_sd_late_on = 1;
		ariel_agc_stop_dump_hook(sd_test_hook);
		struct agc_submit_packet pk = { b, n, 0, { 0 } };
		sceAgcDriverSubmitDcb(&pk);
		ariel_agc_submit_drain();
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	g_lost_mark = -1;
	FILE *f = fopen(out, "r");
	size_t got = f ? fread(text, 1, size - 1, f) : 0;
	text[got] = 0;
	if (f)
		fclose(f);
	unlink(out);
	return WIFEXITED(st) ? WEXITSTATUS(st) : WIFSIGNALED(st) ? -100 - WTERMSIG(st) : -1;
}

static void sd_late_test(const char *tmp)
{
	static char text[16384];
	char base[256], dir[512], name[96], path[640], want[256];
	snprintf(base, sizeof base, "%s/late", tmp);
	uint64_t t = 0;
	uint32_t *mem = NULL;
	int rc = sd_late_child(base, &t, &mem, text, sizeof text);
	bool one = !sd_only_dir(base, dir, sizeof dir);
	static const char lead[] = "[stopdump] 1 pending buffer(s) (the stopped one graphics #";
	const char *line = strstr(text, lead);
	unsigned serial = line ? (unsigned)strtoul(line + strlen(lead), NULL, 10) : 0;
	snprintf(name, sizeof name, "dcb-%u-%" PRIx64 ".bin", serial, t);
	snprintf(path, sizeof path, "%s/%s", dir, name);
	struct stat st;
	bool size_ok = one && !lstat(path, &st) && S_ISREG(st.st_mode) && st.st_size == (off_t)(1u << 20);
	bool same = false;
	FILE *f = size_ok && mem ? fopen(path, "rb") : NULL;
	if (f) {
		uint32_t *got = malloc(1u << 20);
		same = got && fread(got, 1, 1u << 20, f) == (1u << 20) && !memcmp(got, mem, 1u << 20);
		free(got);
		fclose(f);
	}
	char filel[160];
	snprintf(filel, sizeof filel, "file %s 1048576\n", name);
	snprintf(want, sizeof want, "skipped %s: 1048576 of its %u bytes written, the rest past the time bound\n", name,
		 SDL_DW * 4u);
	check_log("stop dump late: the time bound passed after a file's first 1 MiB chunk keeps the file at 1 MiB (its "
		  "bytes), stop.txt names it with 1048576 bytes and says the rest was skipped",
		  rc == 7 && one && serial && size_ok && same && sd_file_has(dir, "stop.txt", filel) &&
			  sd_file_has(dir, "stop.txt", want), text);
	if (mem)
		munmap(mem, (size_t)SDL_DW * 4u);
}

/*
 * Two stops at once (agc_dump.c ariel_agc_stop_dump, the state 0 -> 1 -> 2 compare-exchange): in a
 * forked child, thread A's stop begins the dump and the hook holds it there, before its folder;
 * thread B's stop then finds a dump in progress. A is let go only once B has polled the state (or
 * B has returned): no timing decides it. B must return only after A's dump finished (its folder's
 * stop.txt has the "end:" line when B returns), within the bound (5 s here) and 1 s, saying the
 * other stop's dump finished; one folder in all. Control: test_agc_submit_m34
 * (AGC_STOPDUMP_MUTATION 6, the second stop does not wait) returns before A's folder exists.
 */
static uint64_t sd_now_ns(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}
static volatile int g_sd_b_back, g_sd_b_after_end;
static volatile uint64_t g_sd_b_ns;
static void *sd_stop_a(void *arg)
{
	(void)arg;
	ariel_agc_stop_dump(0, 1, "the test's first stop");
	return NULL;
}
static void *sd_stop_b(void *arg)
{
	(void)arg;
	uint64_t t0 = sd_now_ns();
	ariel_agc_stop_dump(0, 2, "the test's second stop");
	g_sd_b_ns = sd_now_ns() - t0;
	const char *last = ariel_agc_stop_dump_last();
	g_sd_b_after_end = last[0] && sd_file_has(last, "stop.txt", "\nend: ");
	__atomic_store_n(&g_sd_b_back, 1, __ATOMIC_SEQ_CST);
	return NULL;
}

static void sd_two_test(const char *tmp)
{
	static char text[16384];
	char base[256], dir[512];
	snprintf(base, sizeof base, "%s/two", tmp);
	char out[] = "/tmp/test_agc_submit_sd2_XXXXXX";
	int fd = mkstemp(out);
	if (fd < 0) {
		check_log("stop dump two stops: a temporary file", false, "mkstemp");
		return;
	}
	close(fd);
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		if (!freopen(out, "w", stdout))
			_exit(3);
		alarm(30);
		ariel_agc_stop_dump_where(base, base);
		ariel_agc_stop_dump_bound(5000000000ull);
		g_sd_hold_on = 1;
		ariel_agc_stop_dump_hook(sd_test_hook);
		pthread_t a, b;
		if (pthread_create(&a, NULL, sd_stop_a, NULL))
			_exit(4);
		for (unsigned k = 0; k < 10000 && !__atomic_load_n(&g_sd_held, __ATOMIC_SEQ_CST); k++) {
			struct timespec ts = { 0, 1000000 };
			nanosleep(&ts, NULL);
		}
		if (!__atomic_load_n(&g_sd_held, __ATOMIC_SEQ_CST) || pthread_create(&b, NULL, sd_stop_b, NULL))
			_exit(5);
		/* A let go once B polls the state of the dump in progress, or has returned without */
		for (unsigned k = 0; k < 10000 && !__atomic_load_n(&g_sd_polls, __ATOMIC_SEQ_CST) &&
				     !__atomic_load_n(&g_sd_b_back, __ATOMIC_SEQ_CST); k++) {
			struct timespec ts = { 0, 1000000 };
			nanosleep(&ts, NULL);
		}
		__atomic_store_n(&g_sd_release, 1, __ATOMIC_SEQ_CST);
		pthread_join(a, NULL);
		pthread_join(b, NULL);
		printf("[sdtwo] polls %d, B after the end %d, B took %llu ns\n", g_sd_polls, g_sd_b_after_end,
		       (unsigned long long)g_sd_b_ns);
		fflush(stdout);
		_exit(g_sd_b_after_end && g_sd_b_ns < 6000000000ull ? 0 : 6);
	}
	int st = 0;
	waitpid(p, &st, 0);
	FILE *f = fopen(out, "r");
	size_t got = f ? fread(text, 1, sizeof text - 1, f) : 0;
	text[got] = 0;
	if (f)
		fclose(f);
	unlink(out);
	bool one = !sd_only_dir(base, dir, sizeof dir);
	check_log("stop dump two stops: the second stop waits for the first one's dump (returns after its stop.txt "
		  "ends, within the bound and 1 s, saying it finished); one folder",
		  WIFEXITED(st) && WEXITSTATUS(st) == 0 && one && sd_file_has(dir, "stop.txt", "\nend: ") &&
			  strstr(text, "[stopdump] another stop's dump finished (once per process)\n"), text);
}

/*
 * The stopped window first (agc_dump.c sd_window, "The stopped window first"): a graphics buffer
 * whose fence never signals (the fence stop) draws twice with each of six pixel shaders, then
 * waits on memory that holds (WAIT_REG_MEM, equal to 5, at dword 60), then in its window sets
 * SET_BASE and a seventh pixel shader, then a compute-type SET_BASE elsewhere (header bit 1: the CP
 * keeps one base per type, board run 20261218-165803-compute-setbase), and draws indirectly
 * (arguments at the graphics-type SET_BASE + 32), sets a compute program and dispatches, and ends
 * with a RELEASE_MEM whose label never lands (dword 93,
 * the fake GPU writes no label). The hook lets four files through (the buffer, then the bound
 * passes). The window's two programs and its arguments are those files, with their bytes, marked
 * " window" in stop.txt, the window line names dwords 60-93; and every code line of dcb-<n>.txt
 * agrees with the folder: "again" or a size only for a file written, "skipped" for one not.
 * Controls: test_agc_submit_m38 (AGC_STOPDUMP_MUTATION 7, the old order: the six early programs
 * take the files) fails the first check; m39 (8, a program marked written before its file is)
 * says the skipped programs' second mentions "again" and fails the second; m43 (AGC_SETBASE_MUTATION
 * 1, one base for both types) takes the arguments from the compute-type base and fails the first.
 */
#define SDW_CBASE   2240u                       /* the compute-type SET_BASE */
#define SDW_PROG(k) (3072u + 64u * (k))         /* eight programs, 256-byte aligned */
#define SDW_BASE    2192u                       /* SET_BASE; the arguments 32 bytes on */
#define SDW_ARGS    2200u
#define SDW_WAIT    2300u
#define SDW_LABEL   2088u
static int sd_window_child(const char *base, char *text, size_t size)
{
	uint32_t *b = g_arena + FS_BUF, n = 0;
	memset(g_arena, 0, sizeof g_arena);
	for (unsigned p = 0; p < 8; p++) {
		uint32_t *g = g_arena + SDW_PROG(p);
		for (unsigned k = 0; k < 5; k++)
			g[k] = 0xbf800000u;             /* s_nop 0 */
		g[4] = 0xbf800000u + p;                 /* s_nop p: each program's bytes its own */
		g[5] = 0xbf810000u;                     /* s_endpgm */
	}
	for (unsigned p = 0; p < 6; p++) {
		uint64_t va = (uint64_t)(uintptr_t)(g_arena + SDW_PROG(p));
		b[n++] = 0xc0027600u, b[n++] = 0x8u, b[n++] = (uint32_t)(va >> 8), b[n++] = (uint32_t)(va >> 40);
		b[n++] = 0xc0012d00u, b[n++] = 3, b[n++] = 2;   /* DRAW_INDEX_AUTO, twice */
		b[n++] = 0xc0012d00u, b[n++] = 3, b[n++] = 2;
	}
	uint64_t wait = (uint64_t)(uintptr_t)(g_arena + SDW_WAIT), sb = (uint64_t)(uintptr_t)(g_arena + SDW_BASE);
	g_arena[SDW_WAIT] = 5;
	g_arena[SDW_ARGS] = 3, g_arena[SDW_ARGS + 1] = 1;      /* vertex count 3, instance count 1 */
	/* WAIT_REG_MEM (mesa sid.h): function 3 (equal) | memory space, address, reference, mask, interval */
	b[n++] = 0xc0053c00u, b[n++] = 3u | 0x10u, b[n++] = (uint32_t)wait, b[n++] = (uint32_t)(wait >> 32);
	b[n++] = 5, b[n++] = 0xffffffffu, b[n++] = 10;
	b[n++] = 0xc0021100u, b[n++] = 1, b[n++] = (uint32_t)sb, b[n++] = (uint32_t)(sb >> 32);        /* SET_BASE */
	uint64_t w1 = (uint64_t)(uintptr_t)(g_arena + SDW_PROG(6)), w2 = (uint64_t)(uintptr_t)(g_arena + SDW_PROG(7));
	b[n++] = 0xc0027600u, b[n++] = 0x8u, b[n++] = (uint32_t)(w1 >> 8), b[n++] = (uint32_t)(w1 >> 40);
	uint64_t cb_ = (uint64_t)(uintptr_t)(g_arena + SDW_CBASE);
	b[n++] = 0xc0021102u, b[n++] = 1, b[n++] = (uint32_t)cb_, b[n++] = (uint32_t)(cb_ >> 32);     /* compute-type */
	b[n++] = 0xc0032400u, b[n++] = 32, b[n++] = 0, b[n++] = 0, b[n++] = 2;  /* DRAW_INDIRECT, offset 32 */
	b[n++] = 0xc0027600u, b[n++] = 0x20cu, b[n++] = (uint32_t)(w2 >> 8), b[n++] = (uint32_t)(w2 >> 40);
	b[n++] = 0xc0031500u, b[n++] = 1, b[n++] = 1, b[n++] = 1, b[n++] = 1;  /* DISPATCH_DIRECT */
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = b + n;
	c.top = c.cursor_down = b + n + 32;
	sceAgcCbReleaseMem(&c, 0x28, 0, 1, 3, g_arena + SDW_LABEL, 1, 0x77, 0, 1, 0, 0);
	n = (uint32_t)(c.cursor_up - b);
	char out[] = "/tmp/test_agc_submit_sdw_XXXXXX";
	int fd = mkstemp(out);
	if (fd < 0)
		return -2;
	close(fd);
	g_log[0] = 0;
	memset(g_labels, 0, sizeof g_labels);
	g_wait_rc = 1;          /* the fence never signals: the fence stop (no cut in this buffer) */
	g_lost_mark = -1;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		if (!freopen(out, "w", stdout))
			_exit(3);
		alarm(30);
		ariel_agc_stop_dump_where(base, base);
		ariel_agc_stop_dump_bound(20000000000ull);
		g_sd_files_left = 4;
		ariel_agc_stop_dump_hook(sd_test_hook);
		struct agc_submit_packet pk = { b, n, 0, { 0 } };
		sceAgcDriverSubmitDcb(&pk);
		ariel_agc_submit_drain();
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	g_wait_rc = 0;
	FILE *f = fopen(out, "r");
	size_t got = f ? fread(text, 1, size - 1, f) : 0;
	text[got] = 0;
	if (f)
		fclose(f);
	unlink(out);
	return WIFEXITED(st) ? WEXITSTATUS(st) : WIFSIGNALED(st) ? -100 - WTERMSIG(st) : -1;
}

/* every "code" line of dcb-<serial>.txt agrees with the folder: a size or "again" only for a file
 * written, "skipped" only for one not; *skipped_out the skipped lines */
static bool sd_code_lines_agree(const char *dir, unsigned serial, unsigned *skipped_out, char *why, size_t wn)
{
	char path[640];
	snprintf(path, sizeof path, "%s/dcb-%u.txt", dir, serial);
	FILE *f = fopen(path, "r");
	if (!f) {
		snprintf(why, wn, "no %s", path);
		return false;
	}
	char line[512];
	bool ok = true;
	unsigned lines = 0;
	*skipped_out = 0;
	while (fgets(line, sizeof line, f)) {
		unsigned reg, at;
		uint64_t va;
		int used = 0;
		if (sscanf(line, "code %x %u %" SCNx64 "%n", &reg, &at, &va, &used) != 3)
			continue;
		lines++;
		char bin[680];
		struct stat st;
		snprintf(bin, sizeof bin, "%s/dcb-%u-%" PRIx64 ".bin", dir, serial, va);
		bool there = !lstat(bin, &st);
		const char *rest = line + used;
		bool skipped = !strncmp(rest, " skipped", 8);
		*skipped_out += skipped;
		if (skipped == there) {
			ok = false;
			snprintf(why, wn, "%s (the file %s)", line, there ? "written" : "not written");
		}
	}
	fclose(f);
	if (!lines) {
		snprintf(why, wn, "no code line");
		ok = false;
	}
	return ok;
}

static unsigned sd_count(const char *text, const char *line)
{
	unsigned n = 0;
	for (const char *t = text; (t = strstr(t, line)); t += strlen(line))
		n++;
	return n;
}

static void sd_window_test(const char *tmp)
{
	static char text[16384];
	char base[256], dir[512], name[96], want[512], txt[32], why[1400] = "";
	snprintf(base, sizeof base, "%s/window", tmp);
	int rc = sd_window_child(base, text, sizeof text);
	bool one = !sd_only_dir(base, dir, sizeof dir);
	static const char lead[] = "[stopdump] 1 pending buffer(s) (the stopped one graphics #";
	const char *line = strstr(text, lead);
	unsigned serial = line ? (unsigned)strtoul(line + strlen(lead), NULL, 10) : 0;
	snprintf(txt, sizeof txt, "dcb-%u.txt", serial);
	bool ok = rc == 7 && one && serial;
	snprintf(want, sizeof want, "buffer %u: window dwords 60-93: from the wait at dword 60, the last that holds now, "
		 "to the RELEASE_MEM at dword 93, the first after it whose label has not landed\n", serial);
	ok = ok && sd_file_has(dir, "stop.txt", want);
	ok = ok && !sd_file_has(dir, "stop.txt", " first: from the RELEASE_MEM");     /* no landed one: one pass */
	for (unsigned k = 0; k < 3; k++) {
		uint64_t va = (uint64_t)(uintptr_t)(g_arena + (k == 2 ? SDW_ARGS : SDW_PROG(6 + k)));
		size_t bytes = k == 2 ? 16u : 24u;
		snprintf(name, sizeof name, "dcb-%u-%" PRIx64 ".bin", serial, va);
		snprintf(want, sizeof want, "file %s %zu window\n", name, bytes);
		ok = ok && sd_same(dir, name, k == 2 ? g_arena + SDW_ARGS : g_arena + SDW_PROG(6 + k), bytes) &&
		     sd_file_has(dir, "stop.txt", want);
	}
	snprintf(want, sizeof want, "args 79 %#" PRIx64 " 16 window\n", (uint64_t)(uintptr_t)(g_arena + SDW_ARGS));
	ok = ok && sd_file_has(dir, txt, want);
	/* the buffer's file fsynced, the window's three not, one syncfs after them (control m44: four fsyncs) */
	check_log("stop dump window: one fsync (the buffer's file) and one syncfs for the window's three files",
		  sd_count(text, "[sdsync] chunk fsync\n") == 1 && sd_count(text, "[sdsync] window syncfs\n") == 1, text);
	check_log("stop dump window: the window's two programs and its indirect arguments are written first (four files "
		  "let through), with their bytes, marked as the window's in stop.txt, the window dwords 60-93; the draw's "
		  "arguments from the graphics-type base across a compute-type one", ok, text);
	unsigned skipped = 0;
	bool agree = one && serial && sd_code_lines_agree(dir, serial, &skipped, why, sizeof why);
	if (!agree || skipped < 6)
		printf("[agcsubmit] stop dump window: %s; %u skipped code line(s)\n", why, skipped);
	check_log("stop dump window: no again line or size for a program not written, each of its mentions said skipped "
		  "(the early programs past the bound)", agree && skipped >= 6, text);
}

/*
 * The narrowed window first (agc_dump.c sd_window, "Narrowed first"; title F's #1115, 2026-12-18): a
 * graphics buffer whose fence never signals waits on memory that holds (dword 0), draws with each
 * of six pixel shaders (a landed RELEASE_MEM after the third), ends that run with a RELEASE_MEM whose
 * label has landed (each landed label set to its value before the submission), then sets a seventh pixel shader and draws, sets a compute
 * program and dispatches, and ends with a RELEASE_MEM whose label never lands. The hook lets three
 * files through (the buffer, then the bound passes). The two programs after the landed RELEASE_MEM
 * are those files, and stop.txt names the narrowed part. Control: test_agc_submit_m42
 * (AGC_STOPDUMP_MUTATION 9, no narrowed pass: the six earlier programs of the window take the files).
 */
#define SDN_LABEL1  2096u
#define SDN_LABEL0  2104u
static int sd_narrow_child(const char *base, char *text, size_t size, uint32_t *landed_at, uint32_t *end_at)
{
	uint32_t *b = g_arena + FS_BUF, n = 0;
	memset(g_arena, 0, sizeof g_arena);
	for (unsigned p = 0; p < 8; p++) {
		uint32_t *g = g_arena + SDW_PROG(p);
		for (unsigned k = 0; k < 5; k++)
			g[k] = 0xbf800000u;             /* s_nop 0 */
		g[4] = 0xbf800000u + p;                 /* s_nop p: each program's bytes its own */
		g[5] = 0xbf810000u;                     /* s_endpgm */
	}
	uint64_t wait = (uint64_t)(uintptr_t)(g_arena + SDW_WAIT);
	g_arena[SDW_WAIT] = 5;
	/* WAIT_REG_MEM (mesa sid.h): function 3 (equal) | memory space, address, reference, mask, interval */
	b[n++] = 0xc0053c00u, b[n++] = 3u | 0x10u, b[n++] = (uint32_t)wait, b[n++] = (uint32_t)(wait >> 32);
	b[n++] = 5, b[n++] = 0xffffffffu, b[n++] = 10;
	struct cb c;
	for (unsigned p = 0; p < 6; p++) {
		uint64_t va = (uint64_t)(uintptr_t)(g_arena + SDW_PROG(p));
		b[n++] = 0xc0027600u, b[n++] = 0x8u, b[n++] = (uint32_t)(va >> 8), b[n++] = (uint32_t)(va >> 40);
		b[n++] = 0xc0012d00u, b[n++] = 3, b[n++] = 2;   /* DRAW_INDEX_AUTO */
		if (p == 2) {           /* an earlier landed RELEASE_MEM: M is the last one, not this */
			memset(&c, 0, sizeof c);
			c.bottom = c.cursor_up = b + n;
			c.top = c.cursor_down = b + n + 32;
			g_arena[SDN_LABEL0] = 0x77;
			sceAgcCbReleaseMem(&c, 0x28, 0, 1, 3, g_arena + SDN_LABEL0, 1, 0x77, 0, 1, 0, 0);
			n = (uint32_t)(c.cursor_up - b);
		}
	}
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = b + n;
	c.top = c.cursor_down = b + n + 32;
	*landed_at = n;
	g_arena[SDN_LABEL1] = 0x77;             /* landed: the value it writes is there already */
	sceAgcCbReleaseMem(&c, 0x28, 0, 1, 3, g_arena + SDN_LABEL1, 1, 0x77, 0, 1, 0, 0);
	n = (uint32_t)(c.cursor_up - b);
	uint64_t w1 = (uint64_t)(uintptr_t)(g_arena + SDW_PROG(6)), w2 = (uint64_t)(uintptr_t)(g_arena + SDW_PROG(7));
	b[n++] = 0xc0027600u, b[n++] = 0x8u, b[n++] = (uint32_t)(w1 >> 8), b[n++] = (uint32_t)(w1 >> 40);
	b[n++] = 0xc0012d00u, b[n++] = 3, b[n++] = 2;   /* DRAW_INDEX_AUTO */
	b[n++] = 0xc0027600u, b[n++] = 0x20cu, b[n++] = (uint32_t)(w2 >> 8), b[n++] = (uint32_t)(w2 >> 40);
	b[n++] = 0xc0031500u, b[n++] = 1, b[n++] = 1, b[n++] = 1, b[n++] = 1;  /* DISPATCH_DIRECT */
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = b + n;
	c.top = c.cursor_down = b + n + 32;
	*end_at = n;
	sceAgcCbReleaseMem(&c, 0x28, 0, 1, 3, g_arena + SDW_LABEL, 1, 0x77, 0, 1, 0, 0);
	n = (uint32_t)(c.cursor_up - b);
	char out[] = "/tmp/test_agc_submit_sdn_XXXXXX";
	int fd = mkstemp(out);
	if (fd < 0)
		return -2;
	close(fd);
	g_log[0] = 0;
	memset(g_labels, 0, sizeof g_labels);
	g_wait_rc = 1;          /* the fence never signals: the fence stop (no cut in this buffer) */
	g_lost_mark = -1;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		if (!freopen(out, "w", stdout))
			_exit(3);
		alarm(30);
		ariel_agc_stop_dump_where(base, base);
		ariel_agc_stop_dump_bound(20000000000ull);
		g_sd_files_left = 3;
		ariel_agc_stop_dump_hook(sd_test_hook);
		struct agc_submit_packet pk = { b, n, 0, { 0 } };
		sceAgcDriverSubmitDcb(&pk);
		ariel_agc_submit_drain();
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	g_wait_rc = 0;
	FILE *f = fopen(out, "r");
	size_t got = f ? fread(text, 1, size - 1, f) : 0;
	text[got] = 0;
	if (f)
		fclose(f);
	unlink(out);
	return WIFEXITED(st) ? WEXITSTATUS(st) : WIFSIGNALED(st) ? -100 - WTERMSIG(st) : -1;
}

static void sd_narrow_test(const char *tmp)
{
	static char text[16384];
	char base[256], dir[512], name[96], want[512];
	uint32_t landed = 0, end = 0;
	snprintf(base, sizeof base, "%s/narrow", tmp);
	int rc = sd_narrow_child(base, text, sizeof text, &landed, &end);
	bool one = !sd_only_dir(base, dir, sizeof dir);
	static const char lead[] = "[stopdump] 1 pending buffer(s) (the stopped one graphics #";
	const char *line = strstr(text, lead);
	unsigned serial = line ? (unsigned)strtoul(line + strlen(lead), NULL, 10) : 0;
	bool ok = rc == 7 && one && serial;
	snprintf(want, sizeof want, "buffer %u: window dwords %u-%u first: from the RELEASE_MEM at dword %u, the last "
		 "before %u whose label has landed\n", serial, landed, end, landed, end);
	ok = ok && sd_file_has(dir, "stop.txt", want);
	for (unsigned k = 0; k < 2; k++) {
		uint64_t va = (uint64_t)(uintptr_t)(g_arena + SDW_PROG(6 + k));
		snprintf(name, sizeof name, "dcb-%u-%" PRIx64 ".bin", serial, va);
		snprintf(want, sizeof want, "file %s 24 window\n", name);
		ok = ok && sd_same(dir, name, g_arena + SDW_PROG(6 + k), 24u) && sd_file_has(dir, "stop.txt", want);
	}
	check_log("stop dump narrowed window: the two programs after the last landed RELEASE_MEM are written first "
		  "(three files let through), before the window's six earlier programs, and stop.txt names the narrowed "
		  "part", ok, text);	char why[1400] = "";
	unsigned skipped = 0;
	bool agree = one && serial && sd_code_lines_agree(dir, serial, &skipped, why, sizeof why);
	if (!agree)
		printf("[agcsubmit] stop dump narrowed window: %s\n", why);
	check_log("stop dump narrowed window: the code lines of both passes agree with the folder (again or a size only "
		  "for a file written, skipped for one not)", agree, text);
}

static void stop_dump_tests(void)
{
	static char text[16384];
	char tmp[] = "/tmp/test_agc_submit_sdt_XXXXXX";
	if (!mkdtemp(tmp)) {
		check_log("stop dump: a temporary folder", false, "mkdtemp");
		return;
	}
	char base[256], fb[256], dir[512], name[96], want[720], txt[32], ibl[160];
	snprintf(base, sizeof base, "%s/a/stop-dumps", tmp);
	snprintf(fb, sizeof fb, "%s/fallback", tmp);
	/* the image's commit stamp, a file of the test's (build_stamp.h; on the board /etc/arielos-commit) */
	char stamp_file[300], stamp_line[ARIEL_STAMP_LINE];
	snprintf(stamp_file, sizeof stamp_file, "%s/arielos-commit", tmp);
	FILE *sf = fopen(stamp_file, "w");
	if (sf) {
		fputs("phase6-done-3-gabc1234-dirty\n", sf);
		fclose(sf);
	}
	ariel_agc_stop_dump_stamp(stamp_file);
	ariel_stamp_line(stamp_line, sizeof stamp_line, stamp_file, ARIEL_STAMP_HOT, ARIEL_STAMP_SYSRUN, NULL);
	uint32_t n = 0;
	int rc = sd_child(base, fb, false, &n, text, sizeof text);
	ariel_agc_stop_dump_stamp(NULL);
	uint32_t *b = g_arena + FS_BUF;
	uint64_t prog = (uint64_t)(uintptr_t)(g_arena + SDT_PROG), pairs = (uint64_t)(uintptr_t)(g_arena + SDT_PAIRS);
	bool one = !sd_only_dir(base, dir, sizeof dir);
	static const char lead[] = "[stopdump] 1 pending buffer(s) (the stopped one graphics #";
	const char *line = strstr(text, lead);
	const char *stop = strstr(text, "[stop] ");
	snprintf(want, sizeof want, ", in %s\n", dir);
	check_log("stop dump: the cut stop writes one folder under the folder named, its last line names it before the "
		  "stop's own line", rc == 7 && one && line && stop && line < stop && strstr(line, want), text);
	unsigned serial = line ? (unsigned)strtoul(line + strlen(lead), NULL, 10) : 0;
	snprintf(want, sizeof want, "buffer %u: graphics queue #%u, %u dwords at %#" PRIx64 ", the first, being carried "
		 "out, THE STOPPED ONE\n", serial, serial, n, (uint64_t)(uintptr_t)b);
	check_log("stop dump: stop.txt names the stopped buffer, its queue, address, dwords and state",
		  one && serial && sd_file_has(dir, "stop.txt", want) &&
			  sd_file_has(dir, "stop.txt", "a cut not reached in 2 s; graphics queue buffer #"), text);
	{
		static char idx[16384];
		char path[640];
		snprintf(path, sizeof path, "%s/stop.txt", dir);
		FILE *f = fopen(path, "r");
		size_t r = f ? fread(idx, 1, sizeof idx - 1, f) : 0;
		idx[r] = 0;
		if (f)
			fclose(f);
		bool named = !strncmp(stamp_line, "image phase6-done-3-gabc1234-dirty, ariel-run ", 46);
		/* the control: the same judge on that stop.txt with its second line taken out */
		static char cut[16384];
		const char *a = strchr(idx, '\n'), *e = a ? strchr(a + 1, '\n') : NULL;
		snprintf(cut, sizeof cut, "%.*s%s", a ? (int)(a - idx + 1) : 0, idx, e ? e + 1 : "");
		check_log("stop dump: stop.txt's second line names the commits (the image's stamp, ariel-run's), the "
			  "pid line third; the same judge refuses it without the line (control)",
			  one && named && sd_line2_is(idx, stamp_line) && !sd_line2_is(cut, stamp_line), stamp_line);
	}
	snprintf(name, sizeof name, "dcb-%u.bin", serial);
	check_log("stop dump: dcb-<n>.bin holds the buffer's bytes (0600)", one && sd_same(dir, name, b, n * 4u), text);
	snprintf(txt, sizeof txt, "dcb-%u.txt", serial);
	snprintf(name, sizeof name, "dcb-%u-%" PRIx64 ".bin", serial, sdt_target(0));
	snprintf(ibl, sizeof ibl, "ib 7 %#" PRIx64 " 16 call\n", sdt_target(0));
	check_log("stop dump: the jump target written with its bytes and named in dcb-<n>.txt",
		  one && sd_same(dir, name, g_arena + SDT_TARGET, 16) && sd_file_has(dir, txt, ibl), text);
	snprintf(name, sizeof name, "dcb-%u-%" PRIx64 ".bin", serial, sdt_target(SDT_CHAINS));
	snprintf(ibl, sizeof ibl, "ib 0 %#" PRIx64 " 12 chain in %#" PRIx64 "\n", sdt_target(SDT_CHAINS),
		 sdt_target(SDT_CHAINS - 1));
	check_log("stop dump: the jump target at the end of 9 chains (past 8 levels: a chain is not a nested call) "
		  "written with its bytes and named in dcb-<n>.txt",
		  one && sd_same(dir, name, g_arena + SDT_TARGET + 8u * SDT_CHAINS, 12) && sd_file_has(dir, txt, ibl), text);
	snprintf(name, sizeof name, "dcb-%u-%" PRIx64 ".bin", serial, prog);
	/* no wait of this buffer holds: the fallback window (its last 2048 dwords, here all of it) writes
	 * the program first, its line marked " window" (agc_dump.c sd_window) */
	snprintf(ibl, sizeof ibl, "code 0xb020 4 %#" PRIx64 " 24 window\n", prog);
	check_log("stop dump: the draw's pixel shader written to its s_endpgm (24 bytes), named in dcb-<n>.txt",
		  one && sd_same(dir, name, g_arena + SDT_PROG, 24) && sd_file_has(dir, txt, ibl), text);
	char pairsname[64];
	snprintf(pairsname, sizeof pairsname, "file dcb-%u-%" PRIx64 ".bin ", serial, pairs);
	snprintf(ibl, sizeof ibl, "load uc ");
	snprintf(name, sizeof name, "dcb-%u-%" PRIx64 ".bin", serial, pairs);
	check_log("stop dump: one array loaded by three packets: three load lines, one file (written once)",
		  one && sd_file_count(dir, txt, ibl) == 3 && sd_file_count(dir, "stop.txt", pairsname) == 1 &&
			  sd_same(dir, name, g_arena + SDT_PAIRS, 32), text);
	/* a line per file on stdout (the jump targets' are the checks above's) */
	snprintf(name, sizeof name, "dcb-%u-%" PRIx64 ".bin", serial, prog);
	char binname[32];
	snprintf(binname, sizeof binname, "dcb-%u.bin", serial);
	const char *names[4] = { "stop.txt", name, txt, binname };
	bool lines = one;
	for (unsigned k = 0; k < 4; k++) {
		snprintf(want, sizeof want, "[stopdump] %s/%s (", dir, names[k]);
		lines = lines && strstr(text, want);
	}
	check_log("stop dump: a line per file on stdout (stop.txt, the buffer, its lines, the program)", lines, text);

	/* the program's and the targets' page unmapped after the hand-over: the dump says so, no fault */
	char base2[256];
	snprintf(base2, sizeof base2, "%s/b", tmp);
	rc = sd_child(base2, fb, true, &n, text, sizeof text);
	if (rc <= -100)
		printf("[agcsubmit] stop dump unmapped: the child ended by signal %d\n", -100 - rc);
	one = !sd_only_dir(base2, dir, sizeof dir);
	line = strstr(text, lead);
	serial = line ? (unsigned)strtoul(line + strlen(lead), NULL, 10) : 0;
	snprintf(txt, sizeof txt, "dcb-%u.txt", serial);
	snprintf(want, sizeof want, "jump target %#" PRIx64 " (4 dwords, at dword 7): 0 of its bytes readable\n",
		 sdt_target(0));
	snprintf(ibl, sizeof ibl, "code 0xb020 4 %#" PRIx64 " 0 not readable window\n", prog);
	snprintf(name, sizeof name, "dcb-%u.bin", serial);
	check_log("stop dump unmapped: with the program's and the jump target's page unmapped the dump finishes, says "
		  "they are not readable and still writes the buffer",
		  rc == 7 && one && line && sd_file_has(dir, "stop.txt", want) && sd_file_has(dir, txt, ibl) &&
			  sd_same(dir, name, b, n * 4u), text);

	/* a symbolic link on the path: nothing made through it, the fallback used */
	char real[256], link[256], linked[256];
	snprintf(real, sizeof real, "%s/real", tmp);
	snprintf(link, sizeof link, "%s/link", tmp);
	snprintf(linked, sizeof linked, "%s/link/stop-dumps", tmp);
	mkdir(real, 0700);
	int ln = symlink(real, link);
	sd_remove(fb);
	rc = sd_child(linked, fb, false, &n, text, sizeof text);
	DIR *d = opendir(real);
	unsigned inside = 0;
	for (struct dirent *e; d && (e = readdir(d));)
		inside += e->d_name[0] != '.';
	if (d)
		closedir(d);
	bool fbone = !sd_only_dir(fb, dir, sizeof dir);
	snprintf(want, sizeof want, "[stopdump] %s: ", linked);
	check_log("stop dump: a symbolic link on the path is refused (nothing made through it), the fallback folder "
		  "written", ln == 0 && rc == 7 && inside == 0 && strstr(text, want) && fbone &&
			  sd_file_has(dir, "stop.txt", "THE STOPPED ONE"), text);
	sd_remove(tmp);
}

/* the late, two-stop and window cases, each a case group of its own (main, g_groups), each in a
 * temporary folder of its own */
static void sd_in_tmp(void (*test)(const char *tmp))
{
	char tmp[] = "/tmp/test_agc_submit_sdt_XXXXXX";
	if (!mkdtemp(tmp)) {
		check_log("stop dump: a temporary folder", false, "mkdtemp");
		return;
	}
	test(tmp);
	sd_remove(tmp);
}
static void sd_late_group(void)
{
	sd_in_tmp(sd_late_test);
}
static void sd_two_group(void)
{
	sd_in_tmp(sd_two_test);
}
static void sd_window_group(void)
{
	sd_in_tmp(sd_window_test);
	sd_in_tmp(sd_narrow_test);
}

/* the submission's own cases (the buffer's stops, the submission, the rendering wait, C2, M1, the
 * end of a run, multi, the dump); 2: a temporary folder not made */
static int submission_tests(void)
{
	build(true, false);
	unsigned packets = 0, flips = 0;
	ariel_agc_submit_check(g_buf, g_dw, &packets, &flips);
	expect("title A's buffer: 19 packets", packets, 19);
	expect("title A's buffer: one flip", flips, 1);
	expect("the fence left unpatched (address 0) stops", stops(1), 7);
	expect("a type-2 word stops", stops(2), 7);
	expect("a register array not in OFFSET_AND_DATA form stops", stops(3), 7);
	expect("a register offset outside its space (0x10000000) stops", stops(4), 7);
	expect("a flip to a closed port stops", stops(5), 7);
	expect("a packet past the end of the buffer stops", stops(6), 7);
	expect("an INDIRECT_BUFFER of zeros (address 0, 0 dwords) stops", stops(7), 7);
	expect("a release into memory that is not GPU-visible stops", stops(8), 7);
	expect("a predicated flip stops (the CPU does not follow SET_PREDICATION)", stops(9), 7);

	/* the submission: one submission of 5 IBs, then the flip at mark 0, the interrupt at mark 1,
	 * the fence */
	char want[256], one[256];
	expect("a buffer with a flip and an interrupt is carried out", submit_child(0, -1), 0);
	unsigned flip_at = (unsigned)(g_flip - g_buf);
	snprintf(want, sizeof want, "P R0+%u M0 R%u+%u M1 | F1,0,3 I0,0x1234567 W42 E0 ", flip_at, flip_at + 7,
		 g_dw - flip_at - 7);
	g_checks++;
	if (strcmp(g_log, want)) {
		printf("[bad] the submission: got \"%s\", want \"%s\"\n", g_log, want);
		g_bad++;
	} else {
		printf("[agcsubmit] the submission: %s\n", g_log);
	}
	snprintf(one, sizeof one, "%s", want);
	expect("a fence that does not signal in 2 s stops", submit_child(1, -1), 7);

	/* control: mark 0's label never arrives: the flip is not carried out, the run stops (2 s) */
	int lost = submit_child(0, 0);
	g_checks++;
	if (lost != 7 || strstr(g_log, "F1")) {
		printf("[bad] control: a lost mark gave exit %d and \"%s\"\n", lost, g_log);
		g_bad++;
	} else {
		printf("[agcsubmit] control: with mark 0 lost the flip waits and the run stops: \"%s\"\n", g_log);
	}

	/* a rendering wait: the run before it, a gate in its place, the run after; the worker polls the
	 * display buffer and opens the gate once it is free; one that never leaves the screen stops the
	 * run, the gate opened first */
	{
		uint32_t *w = g_arena + 3072;
		struct cb c;
		memset(&c, 0, sizeof c);
		c.bottom = c.cursor_up = w;
		c.top = c.cursor_down = w + 256;
		sceAgcCbNop(&c, 4);
		uint32_t *rw = sceAgcDcbWaitUntilSafeForRendering(&c, 1, 2);
		sceAgcCbNop(&c, 4);
		uint32_t wdw = (uint32_t)(c.cursor_up - w);
		expect("the rendering wait: Ariel's 4-dword NOP", rw && rw[0] == 0xc0021000u && rw[1] == AGC_WAIT_MAGIC &&
		       rw[2] == 1 && rw[3] == 2, 1);
		expect("a rendering wait on a closed port: null, nothing written",
		       sceAgcDcbWaitUntilSafeForRendering(&c, 3, 0) == NULL && c.cursor_up == w + wdw, 1);
		for (int forever = 0; forever < 2; forever++) {
			g_log[0] = 0;
			memset(g_labels, 0, sizeof g_labels);
			g_wait_rc = 0;
			g_lost_mark = -1;
			g_busy_polls = forever ? -1 : 3;
			fflush(stdout);
			pid_t p = fork();
			if (p == 0) {
				struct agc_submit_packet pk = { w, wdw, 0, { 0 } };
				freopen("/dev/null", "w", stdout);
				sceAgcDriverSubmitDcb(&pk);
				ariel_agc_submit_drain();
				_exit(0);
			}
			int st = 0;
			waitpid(p, &st, 0);
			int rc = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
			unsigned off = (unsigned)(w - g_arena);
			if (!forever) {
				snprintf(want, sizeof want, "P R%u+4 G0 R%u+4 | B1,2 B1,2 B1,2 O0 W42 E0 ", off, off + 8);
				g_checks++;
				if (rc || strcmp(g_log, want)) {
					printf("[bad] the rendering wait: exit %d, got \"%s\", want \"%s\"\n", rc, g_log, want);
					g_bad++;
				} else {
					printf("[agcsubmit] the rendering wait: %s\n", g_log);
				}
			} else {
				size_t l = strlen(g_log);
				g_checks++;
				if (rc != 7 || l < 4 || !strstr(g_log, " O0 STOP ")) {
					printf("[bad] a buffer that never leaves the screen: exit %d, \"%.60s...\"\n", rc, g_log);
					g_bad++;
				} else {
					printf("[agcsubmit] control: a buffer that never leaves the screen stops the run after 2 s, "
					       "the gate opened first (exit %d)\n", rc);
				}
			}
		}
		g_busy_polls = 0;
	}

	/* C2 (2026-11-13): a stop after the submission opens every gate of the buffer first, so the GPU
	 * is not left at a gate only the worker opens (BOARD-FACTS/hardware-ngg-cp-shaders 2026-11-09: the kernel then times the
	 * ring out and resets it), and it names the buffer's waits on memory, as a compute buffer's stop
	 * does. The buffer: a SET_SH_REG (so the wait after it stays on the GPU, amendment 2 W2-a), a
	 * WAIT_REG_MEM on arena dword 3460, an interrupt release (cut 0, its mark lost), a rendering
	 * wait (cut 1, a gate). The control is the order in the log: the gate's
	 * opening (O1) before the STOP; before C2 the STOP came with gate 1 never opened. */
	{
		uint32_t *w = g_arena + 3330;
		struct cb c;
		memset(&c, 0, sizeof c);
		c.bottom = c.cursor_up = w;
		c.top = c.cursor_down = w + 100;
		static const uint32_t sh2[2];
		sceAgcCbSetShRegisterRangeDirect(&c, 0x8c, sh2, 2);
		uint32_t wat = (uint32_t)(c.cursor_up - w);
		sceAgcDcbWaitRegMem(&c, 0, 3, 0, 0, g_arena + 3460, 0, 0xffffffffu, 400);
		sceAgcCbReleaseMem(&c, 0x28, 0, 1, 3, g_arena + 3464, 2, 0, 0, 1, 2, 0x77);
		sceAgcDcbWaitUntilSafeForRendering(&c, 1, 2);
		sceAgcCbNop(&c, 4);
		uint32_t wdw = (uint32_t)(c.cursor_up - w);
		while (wat < wdw && ((w[wat] >> 8) & 0xffu) != 0x3cu)      /* the WAIT_REG_MEM packet itself */
			wat += ((w[wat] >> 16) & 0x3fffu) + 2u;
		char out[] = "/tmp/agcsubmit-out-XXXXXX";
		int fd = mkstemp(out);
		g_log[0] = 0;
		memset(g_labels, 0, sizeof g_labels);
		g_wait_rc = 0;
		g_lost_mark = 0;
		g_busy_polls = 0;
		fflush(stdout);
		pid_t p = fd < 0 ? -1 : fork();
		if (p == 0) {
			struct agc_submit_packet pk = { w, wdw, 0, { 0 } };
			freopen(out, "w", stdout);
			sceAgcDriverSubmitDcb(&pk);
			ariel_agc_submit_drain();
			_exit(0);
		}
		int st = 0, rc = -1;
		if (p > 0 && waitpid(p, &st, 0) == p)
			rc = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
		static char said[8192];
		said[0] = 0;
		if (fd >= 0) {
			ssize_t got = read(fd, said, sizeof said - 1);
			said[got > 0 ? got : 0] = 0;
			close(fd);
			unlink(out);
		}
		g_lost_mark = -1;
		expect("C2: a cut not reached after the submission stops", rc, 7);
		check_log("C2: the later gate (cut 1) opened before the stop", strstr(g_log, " O1 STOP ") != NULL, g_log);
		char want_wait[64];
		snprintf(want_wait, sizeof want_wait, "graphics queue buffer #1: wait at dword %u", wat);
		check_log("C2: the graphics stop names the buffer's wait on memory", strstr(said, want_wait) != NULL, said);
	}

	/* M1 (2026-11-17, sdk/PROPOSAL-home-menu-over-title.md): the system closes the title (SIGTERM
	 * from the launcher; ariel-run's handler calls ariel_agc_submit_exiting(), async-signal-safe)
	 * with a buffer at a rendering wait's gate: before, the process died with the gate closed and
	 * the kernel reset the ring (run 20261116-224544, the Home button). The buffer: one rendering
	 * wait (cut 0, a gate) on display buffer 2, busy for 3 polls. (a) the close arrives inside the
	 * submission ioctl: the buffer's gate opens right after it (" | O0 "); this failed with the
	 * gates published after the submission (the window the close fell in). (b) the close comes
	 * before the buffer: its gate opens before its submission ("O0 P "), and the worker does not
	 * hold it for the display buffer (no B poll logged). (c) control: no close, the worker holds
	 * the gate for the 3 polls and opens it after them, as before. */
	for (int mode = 0; mode < 3; mode++) {
		static const char *const name[3] = { "M1 (a) a close during the submission",
						     "M1 (b) a close before the buffer", "M1 (c) control: no close" };
		uint32_t *w = g_arena + 3600;
		struct cb c;
		memset(&c, 0, sizeof c);
		c.bottom = c.cursor_up = w;
		c.top = c.cursor_down = w + 64;
		sceAgcCbNop(&c, 4);
		sceAgcDcbWaitUntilSafeForRendering(&c, 1, 2);
		sceAgcCbNop(&c, 4);
		uint32_t wdw = (uint32_t)(c.cursor_up - w);
		g_log[0] = 0;
		memset(g_labels, 0, sizeof g_labels);
		g_wait_rc = 0;
		g_lost_mark = -1;
		g_busy_polls = 3;
		g_exit_in_submit = mode == 0;
		fflush(stdout);
		pid_t p = fork();
		if (p == 0) {
			struct agc_submit_packet pk = { w, wdw, 0, { 0 } };
			freopen("/dev/null", "w", stdout);
			if (mode == 1)
				ariel_agc_submit_exiting();
			sceAgcDriverSubmitDcb(&pk);
			ariel_agc_submit_drain();
			_exit(0);
		}
		int st = 0, rc = -1;
		if (p > 0 && waitpid(p, &st, 0) == p)
			rc = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
		g_exit_in_submit = false;
		g_busy_polls = 0;
		char what[128];
		snprintf(what, sizeof what, "%s: the buffer is carried out", name[mode]);
		expect(what, rc, 0);
		if (mode == 0)
			check_log("M1 (a) the gate opens right after the submission", strstr(g_log, " | O0 ") != NULL, g_log);
		if (mode == 1) {
			check_log("M1 (b) the gate opens before the submission", strstr(g_log, "O0 P ") == g_log, g_log);
			check_log("M1 (b) no hold for the display buffer", strstr(g_log, "B1,") == NULL, g_log);
		}
		if (mode == 2)
			check_log("M1 (c) control: held 3 polls, then the gate", strstr(g_log, "| B1,2 B1,2 B1,2 O0 ") != NULL,
				  g_log);
	}

	/* the end of a run: after ariel_agc_submit_settle() a title thread's buffer reaches no GPU (it
	 * waits until the exit); with no settle the same buffer reaches the fake GPU (a change of the
	 * title's memory waits for no queue since 2026-12-07, Amendment 1 A1; until 2026-11-10 it called
	 * the settle, and every later buffer of the title waited forever). The settle case is the
	 * control: it proves the check sees a buffer that never arrives. */
	for (int mode = 1; mode >= 0; mode--) {
		static const char *const what[2] = { "control: a buffer with no wait", "a buffer after the settle" };
		static const char *const good[2] = {
			"control: with no wait the same buffer reaches the GPU",
			"after the settle a title's buffer reaches no GPU",
		};
		bool settled = mode == 1;
		build(true, true);
		g_log[0] = 0;
		memset(g_labels, 0, sizeof g_labels);
		g_wait_rc = 0;
		g_lost_mark = -1;
		fflush(stdout);
		pid_t p = fork();
		if (p == 0) {
			freopen("/dev/null", "w", stdout);
			if (settled && ariel_agc_submit_settle(1000000000ull))
				_exit(3);
			pthread_t t;
			if (pthread_create(&t, NULL, submit_thread, NULL))
				_exit(4);
			struct timespec ts = { 0, 300000000 };
			nanosleep(&ts, NULL);
			_exit(strstr(g_log, "P ") ? 1 : 0);
		}
		int st = 0;
		waitpid(p, &st, 0);
		int rc = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
		g_checks++;
		if (rc != (settled ? 0 : 1)) {
			printf("[bad] %s: exit %d, \"%s\"\n", what[mode], rc, g_log);
			g_bad++;
		} else {
			printf("[agcsubmit] %s\n", good[mode]);
		}
	}

	/* sceAgcDriverSubmitMultiDcbs: each non-empty buffer is one submission, in order; a null buffer
	 * of size 0 is skipped, one with a size stops; count 0 submits nothing */
	{
		char twice[512];
		snprintf(twice, sizeof twice, "%s%s", one, one);
		expect("multi: [buf, null of 0 dwords, buf] carried out", multi_child(0), 0);
		expect("multi: two buffers submitted", g_multi_n, 2);
		g_checks++;
		if (strcmp(g_log, twice)) {
			printf("[bad] multi: got \"%s\", want \"%s\"\n", g_log, twice);
			g_bad++;
		} else {
			printf("[agcsubmit] multi: %s\n", g_log);
		}
		expect("multi: count 0 answers 0, nothing submitted", multi_child(1), 0);
		expect("multi: count 0, no buffer", g_multi_n, 0);
		expect("multi: a null array stops", multi_child(2), 7);
		/* control: the same list with the null entry given a size must stop, so the pass above
		 * is the size-0 rule's */
		expect("multi control: a null buffer of 5 dwords stops", multi_child(3), 7);
	}

	/* ARIEL_SUBMIT_DUMP (agc_dump.c): a buffer that points the user data at a table in the arena
	 * and COMPUTE_PGM at a program there; the buffer, the table and the program up to its s_endpgm
	 * are written. Control: a second pointer pair into memory the GPU cannot see (the stack) is
	 * not, and a submission not named in ARIEL_SUBMIT_DUMP_AT writes nothing. */
	{
		char dir[] = "/tmp/ariel-dump-XXXXXX";
		uint32_t hidden[16] = { 0 };
		if (!mkdtemp(dir))
			return 2;
		memset(g_arena, 0, sizeof g_arena);
		uint32_t *table = g_arena + 3000;
		uint32_t *prog = (uint32_t *)(((uintptr_t)(g_arena + 3200) + 255u) & ~(uintptr_t)255u);
		for (unsigned k = 0; k < 128; k++)
			table[k] = 0xa0000000u + k;
		/* s_nop; s_cbranch_execz +1 (over the s_endpgm, to the s_nop); s_endpgm; s_nop; s_endpgm:
		 * LLVM's shape for a pixel shader's early exit, 5 dwords. Control: the same program with
		 * the branch replaced by a s_nop ends at the first s_endpgm, 3 dwords. */
		prog[0] = 0xbf800000u, prog[1] = 0xbf880001u, prog[2] = 0xbf810000u, prog[3] = 0xbf800000u;
		prog[4] = 0xbf810000u, prog[5] = 0x12345678u;
		uint32_t *prog2 = prog + 64;
		prog2[0] = 0xbf800000u, prog2[1] = 0xbf800000u, prog2[2] = 0xbf810000u, prog2[3] = 0xbf800000u;
		prog2[4] = 0xbf810000u, prog2[5] = 0x12345678u;
		uint64_t tva = (uint64_t)(uintptr_t)table, hva = (uint64_t)(uintptr_t)hidden;
		uint64_t pva = (uint64_t)(uintptr_t)prog, pva2 = (uint64_t)(uintptr_t)prog2;
		uint32_t *b = g_arena + 2560, n = 0;
		b[n++] = 0xffff1000u;   /* the 1-dword NOP pad first: the walk goes on after it */
		b[n++] = 0xc0027600u, b[n++] = 0x0c, b[n++] = (uint32_t)tva, b[n++] = (uint32_t)(tva >> 32);
		b[n++] = 0xc0027600u, b[n++] = 0x0e, b[n++] = (uint32_t)hva, b[n++] = (uint32_t)(hva >> 32);
		b[n++] = 0xc0027600u, b[n++] = 0x20c, b[n++] = (uint32_t)(pva >> 8), b[n++] = (uint32_t)(pva >> 40);
		b[n++] = 0xc0031500u, b[n++] = 1, b[n++] = 1, b[n++] = 1, b[n++] = 1;
		setenv("ARIEL_SUBMIT_DUMP", dir, 1);
		setenv("ARIEL_SUBMIT_DUMP_AT", "1,3", 1);
		char extra[96];
		snprintf(extra, sizeof extra, "%" PRIx64 ":40,%" PRIx64 ":40", tva + 1024u, hva);
		setenv("ARIEL_SUBMIT_DUMP_VA", extra, 1);
		fflush(stdout);
		expect("dump: submission 1 is written", ariel_agc_dump(1, b, n), 1);
		expect("dump control: submission 2 is not named, nothing written", ariel_agc_dump(2, b, n), 0);
		char path[256];
		struct stat st;
		snprintf(path, sizeof path, "%s/dcb-1.bin", dir);
		expect("dump: the buffer's dwords", stat(path, &st) ? -1 : st.st_size, n * 4);
		snprintf(path, sizeof path, "%s/dcb-1-%" PRIx64 ".bin", dir, tva);
		expect("dump: 512 bytes of the user-data table", stat(path, &st) ? -1 : st.st_size, 512);
		snprintf(path, sizeof path, "%s/dcb-1-%" PRIx64 ".bin", dir, pva);
		expect("dump: the program past the s_endpgm its branch jumps over (5 dwords)",
		       stat(path, &st) ? -1 : st.st_size, 20);
		/* the control program in submission 3 (named in ARIEL_SUBMIT_DUMP_AT): its own buffer */
		uint32_t *b2 = g_arena + 2700, n2 = 0;
		b2[n2++] = 0xc0027600u, b2[n2++] = 0x20c, b2[n2++] = (uint32_t)(pva2 >> 8), b2[n2++] = (uint32_t)(pva2 >> 40);
		b2[n2++] = 0xc0031500u, b2[n2++] = 1, b2[n2++] = 1, b2[n2++] = 1, b2[n2++] = 1;
		expect("dump: submission 3 is written", ariel_agc_dump(3, b2, n2), 1);
		snprintf(path, sizeof path, "%s/dcb-3-%" PRIx64 ".bin", dir, pva2);
		expect("dump control: a program with no branch past its first s_endpgm ends there (3 dwords)",
		       stat(path, &st) ? -1 : st.st_size, 12);
		snprintf(path, sizeof path, "%s/dcb-1-%" PRIx64 ".bin", dir, hva);
		expect("dump control: the pointer into memory the GPU cannot see is not written", stat(path, &st), -1);
		snprintf(path, sizeof path, "%s/dcb-2.bin", dir);
		expect("dump control: no file for submission 2", stat(path, &st), -1);
		char want[160], line[160];
		snprintf(path, sizeof path, "%s/dcb-1.txt", dir);
		FILE *f = fopen(path, "r");
		snprintf(want, sizeof want, "ptr 0xb030 1 %#" PRIx64 " 512\n", tva);
		expect("dump: the index names the table", f && fgets(line, sizeof line, f) && !strcmp(line, want), 1);
		snprintf(want, sizeof want, "code 0xb830 13 %#" PRIx64 " 20\n", pva);
		expect("dump: then the program, nothing between", f && fgets(line, sizeof line, f) && !strcmp(line, want),
		       1);
		snprintf(want, sizeof want, "range %#" PRIx64 " 64\n", tva + 1024u);
		expect("dump: then the range named in ARIEL_SUBMIT_DUMP_VA", f && fgets(line, sizeof line, f) &&
		       !strcmp(line, want), 1);
		snprintf(want, sizeof want, "range %#" PRIx64 " 64 not GPU-visible, not written\n", hva);
		expect("dump control: a named range the GPU cannot see is not written", f && fgets(line, sizeof line, f) &&
		       !strcmp(line, want), 1);
		if (f)
			fclose(f);
		/* ARIEL_SUBMIT_DUMP_SECONDS: by time, two submissions in a row from each second on. Controls:
		 * the one before the second, the third after it, and submission 1 (in the default list,
		 * which the seconds turn off) are not written. */
		unsetenv("ARIEL_SUBMIT_DUMP_AT");
		unsetenv("ARIEL_SUBMIT_DUMP_VA");
		setenv("ARIEL_SUBMIT_DUMP_SECONDS", "10,20,21", 1);
		expect("dump control: with the seconds, the default list's submission 1 is not written",
		       ariel_agc_dump_at(1, b, n, 0), 0);
		expect("dump control: 1 ms before second 10, not written", ariel_agc_dump_at(600, b, n, 9999), 0);
		expect("dump: the first submission at second 10", ariel_agc_dump_at(601, b, n, 10000), 1);
		expect("dump: and the one after it", ariel_agc_dump_at(602, b, n, 10016), 1);
		expect("dump control: the third after second 10, not written", ariel_agc_dump_at(603, b, n, 10033), 0);
		expect("dump: the first at second 20", ariel_agc_dump_at(1201, b, n, 20000), 1);
		expect("dump: second 21 passing while the pair is written starts no second pair",
		       ariel_agc_dump_at(1202, b, n, 21000), 1);
		expect("dump control: nothing after the pair", ariel_agc_dump_at(1203, b, n, 21016), 0);
		snprintf(path, sizeof path, "%s/dcb-601.bin", dir);
		expect("dump: the file of submission 601", stat(path, &st) ? -1 : st.st_size, n * 4);
		snprintf(path, sizeof path, "%s/dcb-603.bin", dir);
		expect("dump control: no file for submission 603", stat(path, &st), -1);
		unsetenv("ARIEL_SUBMIT_DUMP_SECONDS");
		unsetenv("ARIEL_SUBMIT_DUMP");
		expect("dump: off without ARIEL_SUBMIT_DUMP", ariel_agc_dump(1, b, n), 0);
		printf("[agcsubmit] dump: the buffer, its table and its program written; the hidden pointer and an "
		       "unnamed submission not\n");
	}
	return 0;
}

static void peek_group(void)
{
	peek_checks();
	peek_read_checks();
}

static void context_group(void)
{
	initial_context();
	htile_diag();
	rez_rule();
	nop_draws();
	internal_defaults();
	lot12b();
	context_state();
}

/* the case groups, in the order a full run takes them. A run with arguments (names, each its own
 * argument or a comma list) takes only those, still in this order, so a control runs the group its
 * checks read and not the whole test (system/Makefile, check-agc-submit); each group run prints
 * "[case] <name> ran", which the Makefile counts; an unknown name answers 2 before any case runs */
static int g_sub_rc;
static void submission_group(void)
{
	g_sub_rc = submission_tests();
}
/*
 * parts_tests: a buffer's cuts past 16 (title F's compute buffer on queue 0x20 stopped at its 17th cut,
 * dword 260, 2026-12-18). The system's slots are per part (the part between two waits carried on the
 * CPU, next_part): each part numbers its marks from 0, so a buffer of many parts runs; one part still
 * holds at most 16 (new_cut). The buffers lie at PT_AT of the arena (saved and restored around the
 * group); the waits read PT_LABEL, which holds 1, so each wait holds when first read. Controls:
 * AGC_SLOT_MUTATION 1 (test_agc_submit_m40) numbers the slots by the buffer's cut again, so the marks
 * past 16 are never written and the 40-wait buffers stop; AGC_SLOT_MUTATION 2 (test_agc_submit_m41)
 * writes the buffer's serial in every part, so a mark lost in the second part reads as reached (its
 * slot holds the first part's value). The gates and a flip with its DCC pass in a later part (the
 * review of the 2026-12-18 commit): m40 puts them in slots 1, 3 and 4 (three checks fail), m41 opens both gates
 * with one value (one check fails).
 */
#define PT_AT    100u
#define PT_DW    3190u          /* to 3290, below the compute buffers at ACB_AT (3300) */
#define PT_LABEL 90u
static void pt_wait(struct cb *c, bool gfx)
{
	if (gfx)
		sceAgcDcbWaitRegMem(c, 0, 3, 0, 0, g_arena + PT_LABEL, 1, 0xffffffffu, 400);
	else
		sceAgcAcbWaitRegMem(c, 0, 3, 0, g_arena + PT_LABEL, 1, 0xffffffffu, 400);
}
static void pt_release(struct cb *c, uint32_t ctx)
{
	sceAgcCbReleaseMem(c, 0x28, 0, 1, 3, g_arena + PT_LABEL + 4, 2, 0, 0, 1, 2, ctx);
}
/* `pairs` of (a wait, a release with an interrupt, context 0x100 + i), then `waits` more waits, then
 * `tail` releases (contexts 0x200 + i); its length in dwords */
static uint32_t pt_buffer(bool gfx, unsigned pairs, unsigned waits, unsigned tail)
{
	uint32_t *b = g_arena + PT_AT;
	memset(b, 0, PT_DW * 4);
	struct cb c;
	memset(&c, 0, sizeof c);
	c.bottom = c.cursor_up = b;
	c.top = c.cursor_down = b + PT_DW;
	for (unsigned i = 0; i < pairs; i++) {
		pt_wait(&c, gfx);
		pt_release(&c, 0x100u + i);
	}
	for (unsigned i = 0; i < waits; i++)
		pt_wait(&c, gfx);
	for (unsigned i = 0; i < tail; i++)
		pt_release(&c, 0x200u + i);
	return (uint32_t)(c.cursor_up - b);
}
/* the buffer submitted on queue q (0 graphics) in a child, drained: its exit (7 a stop) */
static int pt_child(uint32_t q, uint32_t dw, int lost_mark, unsigned lost_after)
{
	g_log[0] = 0;
	memset(g_labels, 0, sizeof g_labels);
	g_wait_rc = 0;
	g_lost_mark = lost_mark;
	g_lost_after = lost_after;
	for (unsigned i = 0; i < AGC_CQ_END; i++)
		g_cq_hold[i] = 0;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		freopen("/dev/null", "w", stdout);
		alarm(10);
		struct agc_submit_packet pk = { g_arena + PT_AT, dw, 0, { 0 } };
		if (q)
			sceAgcDriverSubmitAcb(q, &pk);
		else
			sceAgcDriverSubmitDcb(&pk);
		ariel_agc_submit_drain();
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	g_lost_mark = -1;
	g_lost_after = 0;
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
/* the interrupt events in the log, in order, are contexts first..first+n-1 of queue q */
static bool pt_events(uint32_t q, uint32_t first, unsigned n, const char *from)
{
	const char *at = from;
	for (unsigned i = 0; i < n; i++) {
		char ev[32];
		snprintf(ev, sizeof ev, "I%u,%#x ", q, first + i);
		at = strstr(at, ev);
		if (!at)
			return false;
		at += strlen(ev);
	}
	return true;
}
static void parts_tests(void)
{
	static uint32_t saved[4096];
	memcpy(saved, g_arena, sizeof saved);
	g_arena[PT_LABEL] = 1;
	char what[200];

	/* compute: 20 (wait, release) pairs, 20 waits, 16 releases: 40 waits carried on the CPU and 36
	 * marks, 76 cuts; each of the first 20 parts after a wait has one mark (slot 0), the last part 16
	 * (slots 0-15, the most one part takes) */
	uint32_t dw = pt_buffer(false, 20, 20, 16);
	expect("parts: a compute buffer of 40 waits carried on the CPU and 36 interrupt releases (76 cuts) is carried out",
	       pt_child(0x20, dw, -1, 0), 0);
	check_log("parts: compute: 41 submissions, one per part", count_of(g_log, "S32:") == 41, g_log);
	check_log("parts: compute: no slot past 15, the last part's 16 marks M0..M15",
		  !strstr(g_log, "M!") && !strstr(g_log, "M16") && strstr(g_log, " M15 |") != NULL &&
		  count_of(g_log, " M0 ") == 21, g_log);
	check_log("parts: compute: the 36 events in the buffer's order",
		  pt_events(0x20, 0x100, 20, g_log) && pt_events(0x20, 0x200, 16, g_log), g_log);
	check_log("parts: compute: no stop", !strstr(g_log, "STOP"), g_log);

	/* graphics: 20 pairs, 20 waits, 3 releases */
	dw = pt_buffer(true, 20, 20, 3);
	expect("parts: a graphics buffer of 40 waits carried on the CPU and 23 interrupt releases is carried out",
	       pt_child(0, dw, -1, 0), 0);
	check_log("parts: graphics: 41 submissions, one per part, each waited for",
		  count_of(g_log, "P R") == 41 && count_of(g_log, "W42") == 41, g_log);
	check_log("parts: graphics: no slot past 2", !strstr(g_log, "M!") && !strstr(g_log, "M3 "), g_log);
	check_log("parts: graphics: the 23 events in the buffer's order",
		  pt_events(0, 0x100, 20, g_log) && pt_events(0, 0x200, 3, g_log), g_log);

	/* one part of 17 marks still stops, by name, before any submission; 16 passed above */
	dw = pt_buffer(false, 1, 0, 17);
	expect("parts: a compute part of 17 interrupt releases stops", pt_child(0x21, dw, -1, 0), 7);
	check_log("parts: the stop names 16 marks between two waits carried on the CPU, nothing submitted",
		  strstr(g_log, "more than 16 flips, rendering waits and interrupt releases between two waits carried on "
			 "the CPU") && !strstr(g_log, "S33:"), g_log);

	/* the buffer's own bound, 256 cuts: 128 (wait, release) pairs pass; one wait more (257) stops by
	 * name (pairs: a wait is 11 dwords with its tag, too long for 257 waits in PT_DW) */
	dw = pt_buffer(false, 128, 1, 0);
	expect("parts: a compute buffer of 257 cuts stops", pt_child(0x22, dw, -1, 0), 7);
	snprintf(what, sizeof what, "parts: the stop names 256 cuts in one buffer (%u dwords)", dw);
	check_log(what, strstr(g_log, "more than 256 flips") != NULL, g_log);
	dw = pt_buffer(false, 128, 0, 0);
	expect("parts: a compute buffer of 128 waits and 128 releases (256 cuts) is carried out",
	       pt_child(0x22, dw, -1, 0), 0);
	check_log("parts: 256 cuts: the first 64 events in order (the log keeps 4 KiB)", pt_events(0x22, 0x100, 64, g_log), g_log);

	/* a mark lost in the third part (the second with a mark) is waited for, though its slot 0 holds
	 * the second part's value: the 2 s stop names the cut, never a cut reached that the GPU did not
	 * write. The parts: the tag before the first wait, then (release 0x100, M0), then (release
	 * 0x101, M0) */
	dw = pt_buffer(true, 2, 0, 0);
	expect("parts: graphics: a mark lost in the third part stops (the cut not reached in 2 s)",
	       pt_child(0, dw, 0, 2), 7);
	check_log("parts: the stop is the third part's cut, and its event never raised",
		  strstr(g_log, "did not reach a cut") && strstr(g_log, "I0,0x100 ") && !strstr(g_log, "I0,0x101 "),
		  g_log);

	/* gates and a flip in a later part (the review of the 2026-12-18 commit): a graphics buffer of a wait carried on
	 * the CPU, a rendering wait (buffer 2), a second wait carried on the CPU, a rendering wait (buffer
	 * 3), a draw into display buffer 0 (CB0 with DCC), and its flip with the DCC pass. The parts: the
	 * tag before the first wait; gate A (slot 0); gate B (slot 0), then the flip (slot 1) with its pass
	 * (slot 1). Each part's stamps are scripted (g_stamp_parts); the pass's time is known for slot 1
	 * only. Controls: m40 (slots by the buffer's cut: gates 1 and 3, the flip 4) and m41 (the buffer's
	 * serial in every part: both gates open with one value) */
	{
		uint32_t *b = g_arena + PT_AT;
		memset(b, 0, PT_DW * 4);
		struct cb c;
		memset(&c, 0, sizeof c);
		c.bottom = c.cursor_up = b;
		c.top = c.cursor_down = b + PT_DW;
		pt_wait(&c, true);
		sceAgcDcbWaitUntilSafeForRendering(&c, 1, 2);
		pt_wait(&c, true);
		sceAgcDcbWaitUntilSafeForRendering(&c, 1, 3);
		uint32_t n = (uint32_t)(c.cursor_up - b);
		/* CB0 (mesa gfx10.json, context offsets from 0x28000): CB_COLOR0_BASE 0x318 .. DCC_BASE 0x325,
		 * INFO 0x31c with DCC_ENABLE [28], BASE_EXT 0x390, ATTRIB2 0x3b0 (MIP0 64x64); the DCC keys at
		 * 0x200000, the registered metadata 0xC000 after them (capture_targets) */
		const uint64_t cb_va = 0x100000ull, dcc_va = 0x200000ull;
		b[n++] = 0xc00e6900u, b[n++] = 0x318u;          /* SET_CONTEXT_REG, 14 registers */
		for (unsigned r = 0; r < 14; r++)
			b[n++] = r == 0 ? (uint32_t)(cb_va >> 8) : r == 4 ? 1u << 28 : r == 13 ? (uint32_t)(dcc_va >> 8) : 0u;
		b[n++] = 0xc0016900u, b[n++] = 0x390u, b[n++] = 0;      /* CB_COLOR0_BASE_EXT */
		b[n++] = 0xc0016900u, b[n++] = 0x3b0u, b[n++] = 63u << 14 | 63u;   /* CB_COLOR0_ATTRIB2 */
		uint64_t ps = (uint64_t)(uintptr_t)(g_arena + 3072);
		b[n++] = 0xc0027600u, b[n++] = 0x8u, b[n++] = (uint32_t)(ps >> 8), b[n++] = (uint32_t)(ps >> 40);
		b[n++] = 0xc0012d00u, b[n++] = 3, b[n++] = 2;           /* DRAW_INDEX_AUTO */
		c.cursor_up = b + n;
		sceAgcDcbSetFlip(&c, 1, 0, 3, 7);
		dw = (uint32_t)(c.cursor_up - b);
		static uint64_t parts[3][AGC_STAMPS];
		memset(parts, 0, sizeof parts);
		parts[0][AGC_STAMP_START] = 100, parts[0][AGC_STAMP_END] = 300;
		parts[1][AGC_STAMP_START] = 1000, parts[1][AGC_STAMP_GATE_BEFORE(0)] = 2000;
		parts[1][AGC_STAMP_GATE_AFTER(0)] = 3000, parts[1][AGC_STAMP_END] = 4000;
		parts[2][AGC_STAMP_START] = 10000, parts[2][AGC_STAMP_GATE_BEFORE(0)] = 11000;
		parts[2][AGC_STAMP_GATE_AFTER(0)] = 12000, parts[2][AGC_STAMP_MARK(1)] = 15000;
		parts[2][AGC_STAMP_END] = 15500;
		g_stamp_parts = parts;
		g_stamp_nparts = 3;
		g_stamp_jobs = 0;
		g_stamps_on = true;
		g_busy_polls = 0;
		g_log_gate_values = true;
		g_dec_slot = 1, g_dec_ns[0] = 100, g_dec_ns[1] = 500;
		g_slot_va = cb_va, g_slot_meta = dcc_va + 0xc000u;
		int rc = pt_child(0, dw, -1, 0);
		g_stamps_on = false;
		g_stamp_parts = NULL;
		g_log_gate_values = false;
		g_dec_slot = -1;
		g_slot_va = 0;
		expect("parts: gates: a graphics buffer of two waits carried on the CPU, two rendering waits and a flip with "
		       "its DCC pass is carried out", rc, 0);
		unsigned v1 = 0, v2 = 0;
		const char *o1 = strstr(g_log, "O0="), *o2 = o1 ? strstr(o1 + 3, "O0=") : NULL;
		if (o1)
			v1 = (unsigned)strtoul(o1 + 3, NULL, 10);
		if (o2)
			v2 = (unsigned)strtoul(o2 + 3, NULL, 10);
		check_log("parts: gates: three jobs; each gate in slot 0 of its part (G0 twice), the flip's mark and its pass "
			  "in slot 1 of the third (C1, M1)",
			  count_of(g_log, "S0 P ") == 3 && count_of(g_log, " G0 ") == 2 && strstr(g_log, " C1 ") &&
			  strstr(g_log, " M1 ") && !strstr(g_log, " G1 ") && !strstr(g_log, " G3 ") && !strstr(g_log, " M4 "),
			  g_log);
		check_log("parts: gates: each part's gate opens with that part's own value (two values, neither 0)",
			  o1 && o2 && v1 && v2 && v1 != v2 && !strstr(o2 + 3, "O0="), g_log);
		/* the flip's frame: job 1 (300 - 100), job 2 (4000 - 1000 less its gate's 1000), job 3 to the
		 * flip's mark (15000 - 10000 less its gate's 1000) less the pass's 500: title 5700, extra 500 */
		check_log("parts: gates: the flip's frame takes each part's gate stamps and the pass's time of slot 1 "
			  "(title 5700 ns, extra 500, known)", strstr(g_log, "F1,0,3 G5700,500,1 ") != NULL, g_log);
	}

	memcpy(g_arena, saved, sizeof saved);
}

static const struct {
	const char *name;
	void (*run)(void);
} g_groups[] = {
	{ "peek", peek_group },
	{ "compute", compute_queues },
	{ "context", context_group },
	{ "cq_probe", cq_probe_buffers },
	{ "jumps", jumps },
	{ "writes", pending_writes },
	{ "gpu_time", gpu_frame_time },
	{ "eos", end_of_submission },
	{ "mark", submit_mark },
	{ "submission", submission_group },
	{ "flat_slot", flat_slot_tests },
	{ "tess", tess_tests },
	{ "tess_list", tess_list_tests },
	{ "tess_jump", tess_jump_tests },
	{ "tess_dump", tess_dump_tests },
	{ "vert_grp", vert_grp_tests },
	{ "stop_dump", stop_dump_tests },
	{ "sd_late", sd_late_group },
	{ "sd_two", sd_two_group },
	{ "sd_window", sd_window_group },
	{ "alloc_log", alloc_log_tests },
	{ "wa", wa_tests },
	{ "wa_b1", wa_b1_tests },
	{ "wa_rest", wa_rest_tests },
	{ "wb", wb_tests },
	{ "wb_vm", wb_vm_tests },
	{ "stop_settle", stop_settle_tests },
	{ "stop_kernel", stop_kernel_tests },
	{ "parts", parts_tests },
};
#define N_GROUPS (sizeof g_groups / sizeof g_groups[0])

static bool g_take[N_GROUPS];

static int select_groups(int argc, char **argv)
{
	for (unsigned g = 0; g < N_GROUPS; g++)
		g_take[g] = argc < 2;
	for (int a = 1; a < argc; a++) {
		char list[256];
		snprintf(list, sizeof list, "%s", argv[a]);
		for (char *save = NULL, *name = strtok_r(list, ",", &save); name; name = strtok_r(NULL, ",", &save)) {
			unsigned g = 0;
			while (g < N_GROUPS && strcmp(g_groups[g].name, name))
				g++;
			if (g == N_GROUPS) {
				printf("[bad] case group \"%s\": no such group\n", name);
				return -1;
			}
			g_take[g] = true;
		}
	}
	return 0;
}

static void run_group(unsigned g)
{
	if (!g_take[g])
		return;
	g_groups[g].run();
	printf("[case] %s ran\n", g_groups[g].name);
}

static bool group_taken(const char *name)
{
	for (unsigned g = 0; g < N_GROUPS; g++)
		if (!strcmp(g_groups[g].name, name))
			return g_take[g];
	abort();        /* a name not in g_groups: the test's own mistake */
}

int main(int argc, char **argv)
{
	if (select_groups(argc, argv))
		return 2;
	run_group(0);   /* peek: before the shared pages, as always */
	g_log = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (g_log == MAP_FAILED)
		return 2;
	g_multi = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (g_multi == MAP_FAILED)
		return 2;
	g_cq_hold = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (g_cq_hold == MAP_FAILED)
		return 2;
	g_mid2 = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (g_mid2 == MAP_FAILED)
		return 2;
	g_wbf = mmap(NULL, sizeof *g_wbf, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (g_wbf == MAP_FAILED)
		return 2;
	g_ss = mmap(NULL, sizeof *g_ss, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (g_ss == MAP_FAILED)
		return 2;
	g_hang = mmap(NULL, sizeof *g_hang, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (g_hang == MAP_FAILED)
		return 2;
	/* the other cases' cut and fence stops write their stop dumps here (libs/agc_dump.c), removed at
	 * the end, not into /tmp/ariel-stop-dumps */
	static char sd_all[] = "/tmp/test_agc_submit_sda_XXXXXX";
	if (!mkdtemp(sd_all))
		return 2;
	ariel_agc_stop_dump_where(sd_all, sd_all);
	g_log[0] = 0;
	for (unsigned g = 1; g < N_GROUPS; g++) {
		run_group(g);
		if (g_sub_rc)
			return 2;
	}

	/* control: the same buffer, patched, with no defect, must not stop (the submission group's) */
	if (group_taken("submission")) {
		int ctl = stops(0);
		g_checks++;
		if (ctl != 0) {
			printf("[bad] control: the clean buffer stopped (%d)\n", ctl);
			g_bad++;
		} else {
			printf("[agcsubmit] control: the clean buffer passes, so each stop above is its defect's\n");
		}
	}
	sd_remove(sd_all);
	printf("[agcsubmit] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
