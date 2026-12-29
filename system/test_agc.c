// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/agc.c against research/clean-room/agc-defaults.md: sceAgcInit_0090
 * and the register-default tables, read back the way title A's code reads them
 * (eboot.bin+0x3a489d: 12-byte entries, key at +0, bank = word & 3, slot = (word & 0x3fc) >> 2,
 * table[bank][slot] -> the group), and title H's sceAgcInit(8) and sceAgcGetRegisterDefaults() read
 * the way its code reads them (eboot.bin+0x2725d6: bank[0][0] walked for the u32 count at 0x20;
 * 8-byte type entries), and title E's sceAgcInit_0090(12) and its version 12 tables (the version 10
 * data, 12-byte entries), and title I's version 7 tables (data of their own).
 * The groups against their data file, read here (test_data); its controls are
 * builds with a defective agc_regdefs.c (tools/agc_regdefs_test.py --mutant). `test_agc flat12` runs only
 * the flat state's version check, on data made to differ. Run by `make -C system check`. Exit 0 =
 * every expectation held and the control failed as it must.
 */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "agc_defaults.h"
#include "agc_private.h"
#include "agc_regdefs_tsv.h"
#include "process.h"

struct ariel_process g_ariel;

/* the library's context-state memory (agc_private.h; defined in agc_cb.c, not linked here) and the
 * system's memory behind it: plain memory, the GPU address the CPU one, as many times as asked
 * (sceAgcInit allocates once: g_lib_calls) */
struct agc_ctx_mem ariel_agc_ctx;
static uint64_t g_lib_mem[2][AGC_CTX_LIST_MAX];
static unsigned g_lib_calls;
static int f_lib_mem(uint32_t bytes, bool gpu_writes, uint64_t *va, void **cpu)
{
	if (g_lib_calls >= 2 || bytes > sizeof g_lib_mem[0])
		return -1;
	void *p = g_lib_mem[g_lib_calls++];
	memset(p, 0, bytes);
	*va = (uint64_t)(uintptr_t)p;
	*cpu = p;
	(void)gpu_writes;
	return 0;
}
static const struct agc_gpu_ops g_fake = { .lib_mem = f_lib_mem };
const struct agc_gpu_ops *ariel_agc_gpu(void)
{
	return &g_fake;
}

void ariel_stop(const char *why)
{
	printf("[stop] %s", why);
	fflush(stdout);
	_exit(7);
}

static int g_trinity;           /* what libkernel answers in this test (kernel_time.c answers 0) */
int sceKernelIsTrinityMode(void)
{
	return g_trinity;
}

int sceAgcGetIsTrinityMode(uint8_t *flag);
int sceAgcSuspendPoint(void);
int sceAgcInit_0090(uint32_t *state, uint32_t version);
int sceAgcInit(uint32_t version);
void *sceAgcGetRegisterDefaults(void);
int sceAgcGetDefaultCxStateFlat(void *outState, uint32_t size);
void *sceAgcGetRegisterDefaults2(uint32_t version);
void *sceAgcGetRegisterDefaults2Internal(uint32_t version);
int ariel_agc_init_version(void);
int sceAgcSetAmmSemaphoreMemory(void *memory, uint64_t sizeInBytes);
int sceAgcSetSemaphoreMemory(void *memory, uint64_t sizeInBytes);
int sceAgcGetSemaphoreLabel(uint32_t index, void **label);
static void test_semaphores(void);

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

/* the title's lookup: the group's first register pair as one 64-bit word, or ~0 (its sentinel) */
static const uint32_t *lookup_n(const void *table, uint32_t key, uint32_t *count_out, unsigned stride)
{
	const uint8_t *t = table;
	const uint8_t *types = *(const uint8_t *const *)(t + 0x30);
	uint32_t n = *(const uint32_t *)(t + 0x38);
	for (uint32_t i = 0; i < n; i++) {
		if (*(const uint32_t *)(types + stride * i) != key)
			continue;
		uint32_t w = *(const uint32_t *)(types + stride * i + 4);
		const uint8_t *bank = *(const uint8_t *const *)(t + 8 * (w & 3));
		if (count_out)
			*count_out = i;
		return bank ? *(const uint32_t *const *)(bank + 2 * (w & 0x3fc)) : NULL;
	}
	return NULL;
}

static const uint32_t *lookup(const void *table, uint32_t key, uint32_t *count_out)
{
	return lookup_n(table, key, count_out, 12);
}

/* every group of the source data found by its key with its registers; returns the mismatches */
static int check_table_n(const char *name, const void *table, const struct agc_def_group *g, unsigned n,
			 uint32_t flip_offset, unsigned stride)
{
	int bad = 0;
	if (*(const uint32_t *)((const uint8_t *)table + 0x38) != n)
		bad++;
	for (unsigned i = 0; i < n; i++) {
		const uint32_t *r = lookup_n(table, g[i].hash, NULL, stride);
		if (!r) {
			bad++;
			continue;
		}
		for (unsigned k = 0; k < g[i].count; k++) {
			uint32_t want = g[i].regs[k].value ^ (g[i].regs[k].offset == flip_offset ? 1u : 0u);
			if (r[2 * k] != g[i].regs[k].offset || r[2 * k + 1] != want)
				bad++;
		}
	}
	if (bad && flip_offset == ~0u)
		printf("[bad] %s: %d mismatches\n", name, bad);
	return bad;
}

static int check_table(const char *name, const void *table, const struct agc_def_group *g, unsigned n,
		       uint32_t flip_offset)
{
	return check_table_n(name, table, g, n, flip_offset, 12);
}

/* title H's walk (eboot.bin+0x274310): bank b's registers as one array from bank[b][0], counts[b]
 * long; every group of bank b must lie in it, in slot order, one after another. Returns the
 * mismatches; *regs_out the count at 0x20 + 4 * b. */
static int check_bank_walk(const void *table, const struct agc_def_group *g, unsigned n, unsigned b,
			   uint32_t *regs_out)
{
	const uint8_t *t = table;
	const uint32_t *const *bank = *(const uint32_t *const *const *)(t + 8 * b);
	uint32_t count = *(const uint32_t *)(t + 0x20 + 4 * b);
	*regs_out = count;
	if (!bank)
		return count != 0;
	const uint32_t *walk = bank[0];
	int bad = 0;
	uint32_t at = 0;
	for (unsigned slot = 0; slot < 0x100; slot++)
		for (unsigned i = 0; i < n; i++) {
			if (g[i].space != b || g[i].index != slot)
				continue;
			bad += bank[slot] != walk + 2 * at;
			for (unsigned k = 0; k < g[i].count; k++, at++)
				bad += at >= count || walk[2 * at] != g[i].regs[k].offset || walk[2 * at + 1] != g[i].regs[k].value;
		}
	return bad + (at != count);
}

static int stops_for(void *(*fn)(uint32_t), uint32_t version)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		fn(version);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/*
 * The context-state memory sceAgcInit sets up (agc.c ctx_mem_init; sdk/PROPOSAL-context-state.md
 * C-A; research/libSceAgc-spec/context-state-op-and-board.md and the module's initializer,
 * module+0x8a20): the label {0, 1}; the list of version 13 = version 11's public context bank (488
 * registers over 479 offsets) and its internal one (8 offsets of their own): 487 pairs, sorted;
 * the merge rule on made-up banks: the internal value wins over the public one at one offset.
 * Called right after the first initialisation (sceAgcInit_0090(13)); a second one keeps it.
 */
static int list_sorted(const uint32_t *l, uint32_t n)
{
	for (uint32_t i = 0; i < n; i++)
		if (l[2 * i] >= AGC_CTX_LIST_MAX || (i && l[2 * i] <= l[2 * i - 2]))
			return 0;
	return 1;
}

static void test_ctx_mem(void)
{
	const struct agc_ctx_mem *m = &ariel_agc_ctx;
	expect("ctx: ready after the first sceAgcInit*", m->ready, 1);
	expect("ctx: label {0, 1}", m->label_cpu && m->label_cpu[0] == 0 && m->label_cpu[1] == 1, 1);
	expect("ctx: the label from the GPU-written heap, then the list (two allocations)", g_lib_calls, 2);
	expect("ctx: version 13's list, 487 pairs", m->count, 487);
	expect("ctx: the list sorted by offset, every offset below 0x400", m->list_cpu && list_sorted(m->list_cpu, m->count),
	       1);
	/* control: the sort check sees two pairs out of order */
	uint32_t swapped[4] = { 0x10, 1, 0x0f, 2 };
	expect("ctx control: an unsorted list is seen", list_sorted(swapped, 2), 0);
	/* one known pair of each bank: CB_COLOR_CONTROL 0x202 = 0x00cc0010 (Kyty
	 * 4733b7e Graphics.cpp:840) */
	uint32_t v202 = 0;
	for (uint32_t i = 0; m->list_cpu && i < m->count; i++)
		if (m->list_cpu[2 * i] == 0x202u)
			v202 = m->list_cpu[2 * i + 1];
	expect("ctx: offset 0x202 holds the public default", v202, 0x00cc0010u);

	/* the merge rule: an offset in both banks takes the internal value; sorted output */
	static const struct agc_reg pub[] = { { 0x30, 0xaaaa }, { 0x10, 0x1111 }, { 0x20, 0x2222 } };
	static const struct agc_reg in[] = { { 0x20, 0xbbbb }, { 0x05, 0x0505 } };
	uint32_t out[2 * AGC_CTX_LIST_MAX];
	int n = ariel_agc_ctx_list(pub, 3, in, 2, out);
	expect("ctx merge: 4 offsets", n, 4);
	expect("ctx merge: sorted 0x5 0x10 0x20 0x30", out[0] == 0x5 && out[2] == 0x10 && out[4] == 0x20 && out[6] == 0x30, 1);
	expect("ctx merge: the internal value wins at 0x20", out[5], 0xbbbb);
	/* control: without the internal bank 0x20 keeps the public value */
	n = ariel_agc_ctx_list(pub, 3, NULL, 0, out);
	expect("ctx merge control: public only, 0x20 is 0x2222", n == 3 && out[3] == 0x2222u ? 1 : 0, 1);
	static const struct agc_reg far[] = { { 0x400, 1 } };
	expect("ctx merge: an offset at 0x400 is refused", ariel_agc_ctx_list(far, 1, NULL, 0, out), -1);

	/* a later initialisation with another version keeps the first list (module+0x8efd..+0x8f7d) */
	uint64_t list = m->list_va;
	expect("ctx: sceAgcInit(11) answers 0", sceAgcInit(11), 0);
	expect("ctx: the first list stays, nothing allocated again", m->list_va == list && g_lib_calls == 2 &&
	       m->version == 13u, 1);
	expect("ctx: version recorded 11", ariel_agc_init_version(), 11);
	uint32_t st;
	sceAgcInit_0090(&st, 13);
}

/*
 * The context-state list of a first sceAgcInit_0090(12) (title E), in a process of its own (only
 * the first initialisation builds a list): the version 10 tables' context banks, 487 pairs (the
 * same pairs as version 11's: the two tables' context banks agree), sorted, 0x202 = 0x00cc0010.
 * The module's trinity patch (module+0x90ce): on a trinity answer the pair of offset 0x212 would
 * take 0x2400; version 10's context banks have no 0x212 (its 0x212 is an SH register), so the
 * module prints its "incomplete" message and leaves the list. Each child prints one line the
 * parent reads; controls: the base console's answer gives no message, and the patch rule on a
 * made-up list patches only 0x212.
 */
struct ctx_run {
	int ok, msg;
	uint32_t has_list, version, count, sorted, v202, v212;
};

static struct ctx_run ctx_child(uint32_t version, int trinity)
{
	struct ctx_run r = { 0 };
	int fd[2];
	if (pipe(fd))
		return r;
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		close(fd[0]);
		dup2(fd[1], 1);
		g_trinity = trinity;
		uint32_t st;
		sceAgcInit_0090(&st, version);
		const struct agc_ctx_mem *m = &ariel_agc_ctx;
		uint32_t v202 = 0, v212 = 0;
		for (uint32_t i = 0; m->list_cpu && i < m->count; i++) {
			if (m->list_cpu[2 * i] == 0x202u)
				v202 = m->list_cpu[2 * i + 1];
			if (m->list_cpu[2 * i] == 0x212u)
				v212 = m->list_cpu[2 * i + 1];
		}
		printf("RES %u %u %u %u %#x %#x\n", m->list_va != 0, m->version, m->count,
		       m->list_cpu && list_sorted(m->list_cpu, m->count), v202, v212);
		fflush(stdout);
		_exit(0);
	}
	close(fd[1]);
	static char out[4096];
	size_t got = 0;
	ssize_t k;
	while (got < sizeof out - 1 && (k = read(fd[0], out + got, sizeof out - 1 - got)) > 0)
		got += (size_t)k;
	out[got] = 0;
	close(fd[0]);
	int st = 0;
	waitpid(p, &st, 0);
	const char *res = strstr(out, "RES ");
	r.ok = WIFEXITED(st) && WEXITSTATUS(st) == 0 && res &&
	       sscanf(res, "RES %u %u %u %u %x %x", &r.has_list, &r.version, &r.count, &r.sorted, &r.v202, &r.v212) == 6;
	r.msg = strstr(out, "[libSceAgc] Default context state is incomplete.") != NULL;
	return r;
}

static void test_ctx_v12(void)
{
	struct ctx_run r = ctx_child(12, 0);
	expect("ctx v12: the child ran", r.ok, 1);
	expect("ctx v12: a list for version 12", r.has_list && r.version == 12u, 1);
	expect("ctx v12: 487 pairs, sorted", r.count == 487u && r.sorted, 1);
	expect("ctx v12: offset 0x202 holds the public default", r.v202, 0x00cc0010u);
	expect("ctx v12: the base console prints no message", r.msg, 0);
	r = ctx_child(12, 1);
	expect("ctx v12, trinity: the list stays, no 0x212 pair", r.ok && r.count == 487u && r.v212 == 0u, 1);
	expect("ctx v12, trinity: the module's message", r.msg, 1);
	r = ctx_child(12, 0x100);
	expect("ctx v12, trinity answer 0x100 (low byte 0): no message", r.ok && r.count == 487u && r.msg == 0, 1);
	r = ctx_child(13, 1);
	expect("ctx v13, trinity: never patched, no message", r.ok && r.has_list && r.msg == 0, 1);
	r = ctx_child(10, 0);
	expect("ctx v10: no list (operations 0 and 3 stop)", r.ok && !r.has_list, 1);

	uint32_t l[6] = { 0x201, 7, 0x212, 0, 0x213, 9 };
	expect("ctx patch: 0x212 found", ariel_agc_ctx_trinity_patch(l, 3), 1);
	expect("ctx patch: 0x212 = 0x2400, the others kept", l[3] == 0x2400u && l[1] == 7u && l[5] == 9u, 1);
	uint32_t l2[4] = { 0x201, 7, 0x213, 9 };
	expect("ctx patch control: no 0x212, nothing written", ariel_agc_ctx_trinity_patch(l2, 2) == 0 && l2[1] == 7u &&
	       l2[3] == 9u, 1);
}

/*
 * Version 7 (title I): its getters hand out tables of their own, 126 public and 21 internal groups, the
 * keys title I looks up. Against version 10: two public keys fewer, asked for by no lookup of title I;
 * against version 8's internal groups: CxNggModeCntl fewer. Every group by its key through title A's
 * lookup, title I's too (12-byte entries). The controls: version 10's data, and one changed value, are
 * seen to differ. The context list (title I calls operation 3) has 481 pairs, version 12's 487 without the 6 of the
 * internal context groups version 7 lacks.
 */
static void test_v7(void)
{
	void *p7 = sceAgcGetRegisterDefaults2(7), *i7 = sceAgcGetRegisterDefaults2Internal(7);
	expect("v7: the same tables again", sceAgcGetRegisterDefaults2(7) == p7 && sceAgcGetRegisterDefaults2Internal(7) == i7,
	       1);
	expect("v7: tables of its own", p7 != sceAgcGetRegisterDefaults2(10) && p7 != sceAgcGetRegisterDefaults2(11) &&
	       i7 != sceAgcGetRegisterDefaults2Internal(10) && i7 != sceAgcGetRegisterDefaults2Internal(11), 1);
	expect("v7: public groups", *(uint32_t *)((uint8_t *)p7 + 0x38), 126);
	expect("v7: internal groups", *(uint32_t *)((uint8_t *)i7 + 0x38), 21);
	expect("v7: public, every group by its key",
	       check_table("v7 public", p7, agc_defaults_v7_primary, agc_defaults_v7_primary_count, ~0u), 0);
	expect("v7: internal, every group by its key",
	       check_table("v7 internal", i7, agc_defaults_v7_internal, agc_defaults_v7_internal_count, ~0u), 0);
	uint32_t c[4], ci[4];
	int wb = 0;
	for (unsigned b = 0; b < 4; b++) {
		wb += check_bank_walk(p7, agc_defaults_v7_primary, agc_defaults_v7_primary_count, b, &c[b]);
		wb += check_bank_walk(i7, agc_defaults_v7_internal, agc_defaults_v7_internal_count, b, &ci[b]);
	}
	expect("v7: public counts 481 159 27 0", c[0] == 481 && c[1] == 159 && c[2] == 27 && c[3] == 0, 1);
	expect("v7: internal counts 3 15 0 5", ci[0] == 3 && ci[1] == 15 && ci[2] == 0 && ci[3] == 5, 1);
	expect("v7: each bank one array, in slot order", wb, 0);
	expect("v7: no UcMemoryMappingMask, no CxDualSourceBlendControl", lookup(p7, 0x4cc673a0u, NULL) ||
	       lookup(p7, 0xa6d12629u, NULL), 0);
	expect("v7: no internal CxNggModeCntl", lookup(i7, 0xd427322fu, NULL) != NULL, 0);
	unsigned n;
	const struct agc_def_group *g = agc_internal_groups(7, &n);
	expect("v7: its internal groups for the preamble", g == agc_defaults_v7_internal && n == 21, 1);

	expect("v7 control: version 10's public data is seen to differ (two keys, the count)",
	       check_table_n("v7 control", p7, agc_defaults_v10_primary, agc_defaults_v10_primary_count, 0xffffu, 12), 3);
	expect("v7 control: version 8's internal data is seen to differ (one key, the count)",
	       check_table_n("v7 control", i7, agc_defaults_v8_internal, agc_defaults_v8_internal_count, 0xffffu, 12), 2);
	expect("v7 control: one changed value is one mismatch",
	       check_table("v7 control", p7, agc_defaults_v7_primary, agc_defaults_v7_primary_count, 0x202), 1);

	struct ctx_run r = ctx_child(7, 0);
	expect("ctx v7: a list for version 7", r.ok && r.has_list && r.version == 7u, 1);
	expect("ctx v7: 481 pairs, sorted", r.count == 481u && r.sorted, 1);
	expect("ctx v7: offset 0x202 holds the public default", r.v202, 0x00cc0010u);
	expect("ctx v7: the base console prints no message", r.msg, 0);
	r = ctx_child(7, 1);
	expect("ctx v7, trinity: the list stays, no 0x212 pair, the module's message", r.ok && r.count == 481u &&
	       r.v212 == 0u && r.msg == 1, 1);
	r = ctx_child(8, 0);
	expect("ctx v8 control: no list", r.ok && !r.has_list, 1);
}

/* ---- the groups against research/clean-room/agc-defaults.tsv (its section 10, checks 1 and 3 to 6) ---- */

static const uint32_t *bank_regs(const void *table, unsigned b, uint32_t *n)
{
	const uint32_t *const *bank = *(const uint32_t *const *const *)((const uint8_t *)table + 8 * b);
	*n = *(const uint32_t *)((const uint8_t *)table + 0x20 + 4 * b);
	return bank ? bank[0] : NULL;
}

/* 1: every row of the file's table is at its key and pair, and the table has no more groups or registers */
static int tsv_mismatches(const void *table, const char *name)
{
	unsigned nkeys = 0, nregs[4] = { 0 };
	int bad = 0;
	for (unsigned i = 0; i < g_tsv_n; i++) {
		const struct tsv_row *t = &g_tsv[i];
		if (!tsv_in(t, name))
			continue;
		nregs[t->bank]++;
		nkeys += t->pair == 0;
		const uint32_t *r = lookup(table, t->key, NULL);
		uint32_t n;
		const uint32_t *first = bank_regs(table, t->bank, &n);
		if (!r || !first || r < first || r + 2 * t->pair >= first + 2 * n || r[2 * t->pair] != t->offset ||
		    r[2 * t->pair + 1] != t->value) {
			printf("[bad] TSV: %s key %#x pair %u is not %#x = %#x\n", name, t->key, t->pair, t->offset, t->value);
			bad++;
		}
	}
	bad += *(const uint32_t *)((const uint8_t *)table + 0x38) != nkeys;
	for (unsigned b = 0; b < 4; b++) {
		uint32_t n;
		bank_regs(table, b, &n);
		bad += n != nregs[b];
	}
	return bad + (nkeys == 0);
}

/* 3: the type entries follow bank, then key, and each bank's slots count up from 0 along them */
static int order_mismatches(const void *table)
{
	const uint32_t *e = *(const uint32_t *const *)((const uint8_t *)table + 0x30);
	uint32_t n = *(const uint32_t *)((const uint8_t *)table + 0x38), slot = 0;
	int bad = 0;
	for (uint32_t i = 0; i < n; i++, slot++) {
		if (i && (e[3 * i + 1] & 3) != (e[3 * i - 2] & 3))
			slot = 0;
		if (i && ((e[3 * i + 1] & 3) < (e[3 * i - 2] & 3) || (slot && e[3 * i] <= e[3 * i - 3])))
			bad++;
		bad += e[3 * i + 1] >> 2 != slot;
	}
	return bad;
}

/* 4: an offset has one value in a version's public and internal tables together */
static int value_conflicts(const void *pub, const void *in)
{
	static uint32_t val[4][0x4000];
	static uint8_t have[4][0x4000];
	int bad = 0;
	memset(have, 0, sizeof have);
	for (unsigned k = 0; k < 2; k++)
		for (unsigned b = 0; b < 4; b++) {
			uint32_t n;
			const uint32_t *r = bank_regs(k ? in : pub, b, &n);
			for (uint32_t i = 0; r && i < n; i++) {
				uint32_t off = r[2 * i];
				bad += off >= 0x4000 || (have[b][off] && val[b][off] != r[2 * i + 1]);
				if (off < 0x4000)
					val[b][off] = r[2 * i + 1], have[b][off] = 1;
			}
		}
	return bad;
}

/* 5: the registers title F derives from three groups (F+0xd75a0): the control points' are the 16 of
 * PA_SC_PERFCOUNTER0_LO..7_HI, each once, the others SCRATCH_REG1..7 */
static int reach_mismatches(const void *pub)
{
	const uint32_t *cp = lookup(pub, 0xf9ec4f85u, NULL), *alpha = lookup(pub, 0x195d37d2u, NULL),
		       *win = lookup(pub, 0x4626b750u, NULL);
	if (!cp || !alpha || !win)
		return 1;
	uint32_t points = 0, scratch[8];
	int bad = 0;
	for (unsigned i = 0; i < 4; i++)
		for (unsigned add = 0; add <= 12; add += 4)
			if (cp[2 * i] + add - 0x1140u < 16u)
				points |= 1u << (cp[2 * i] + add - 0x1140u);
	for (unsigned i = 0; i < 2; i++) {
		scratch[4 * i] = alpha[2 * i] + 2 * i;
		scratch[4 * i + 1] = alpha[2 * i] + 2 * i + 4;
		scratch[4 * i + 2] = win[2 * i];
		scratch[4 * i + 3] = win[2 * i] + 2;
	}
	for (unsigned i = 0; i < 8; i++)
		bad += scratch[i] < 0x41 || scratch[i] > 0x47;
	return bad + (points != 0xffffu);
}

/* 6: the depth target's DB_HTILE_SURFACE (0x2af): the only pair of 17 to hold it, or -1 */
static int htile_pair(const void *pub, uint32_t pairs, uint32_t next_key)
{
	const uint32_t *r = lookup(pub, 0x67096014u, NULL), *next = lookup(pub, next_key, NULL);
	int at = -1;
	if (!r || !next || next != r + 2 * pairs)
		return -2;
	for (uint32_t i = 0; i < pairs; i++)
		if (r[2 * i] == 0x2af)
			at = at == -1 ? (int)i : -3;
	return at;
}

static void test_data(void)
{
	void *p10 = sceAgcGetRegisterDefaults2(10), *i10 = sceAgcGetRegisterDefaults2Internal(10);
	void *p11 = sceAgcGetRegisterDefaults2(11), *i11 = sceAgcGetRegisterDefaults2Internal(11);
	void *p7 = sceAgcGetRegisterDefaults2(7), *i7 = sceAgcGetRegisterDefaults2Internal(7);
	expect("TSV: 712 rows read", tsv_load(), 712);
	expect("TSV: version 7's public table", tsv_mismatches(p7, "v7p"), 0);
	expect("TSV: version 7's internal table", tsv_mismatches(i7, "v7i"), 0);
	expect("TSV: version 10's public table", tsv_mismatches(p10, "v10p"), 0);
	expect("TSV: version 10's internal table", tsv_mismatches(i10, "v10i"), 0);
	expect("TSV: version 11's public table", tsv_mismatches(p11, "v11p"), 0);
	expect("TSV: version 11's internal table", tsv_mismatches(i11, "v11i"), 0);
	/* version 8 has no getter: the groups the system sends */
	unsigned n8, regs = 0, seen = 0, want = 0;
	const struct agc_def_group *g8 = agc_internal_groups(8, &n8);
	for (unsigned i = 0; i < n8; i++)
		regs += g8[i].count;
	for (unsigned i = 0; i < g_tsv_n; i++)
		if (tsv_in(&g_tsv[i], "v8i")) {
			const struct tsv_row *t = &g_tsv[i];
			want++;
			for (unsigned k = 0; k < n8; k++)
				seen += g8[k].space == t->bank && g8[k].hash == t->key && t->pair < g8[k].count &&
					g8[k].regs[t->pair].offset == t->offset && g8[k].regs[t->pair].value == t->value;
		}
	expect("TSV: version 8's internal groups, 22 of 24 registers", n8 == 22 && regs == 24 && want == 24 && seen == 24, 1);

	expect("order: version 7, by bank and key, slots from 0", order_mismatches(p7) + order_mismatches(i7), 0);
	expect("order: version 10, by bank and key, slots from 0", order_mismatches(p10) + order_mismatches(i10), 0);
	expect("order: version 11, by bank and key, slots from 0", order_mismatches(p11) + order_mismatches(i11), 0);
	expect("one value: version 7, each offset", value_conflicts(p7, i7), 0);
	expect("one value: version 10, each offset", value_conflicts(p10, i10), 0);
	expect("one value: version 11, each offset", value_conflicts(p11, i11), 0);
	expect("FSR reach: version 7", reach_mismatches(p7), 0);
	expect("FSR reach: version 10", reach_mismatches(p10), 0);
	expect("FSR reach: version 11", reach_mismatches(p11), 0);
	/* the group after the depth target's in bank 0 starts right past its last pair */
	uint32_t next = ~0u;
	for (unsigned i = 0; i < g_tsv_n; i++)
		if (g_tsv[i].bank == 0 && g_tsv[i].key > 0x67096014u && g_tsv[i].key < next && tsv_in(&g_tsv[i], "v10p") &&
		    tsv_in(&g_tsv[i], "v11p"))
			next = g_tsv[i].key;
	expect("depth group: version 11, 17 pairs, DB_HTILE_SURFACE at 13", htile_pair(p11, 17, next), 13);
	expect("depth group: version 10, 16 pairs without DB_HTILE_SURFACE", htile_pair(p10, 16, next), -1);
	expect("depth group: version 7, 16 pairs without DB_HTILE_SURFACE", htile_pair(p7, 16, next), -1);
	printf("[agc] the register defaults are the data file's, in key order, one value per offset\n");
}

/* the flat context state takes the table the version's getter hands out, for each of the five */
static void test_flat_version(void)
{
	static const uint32_t k_version[] = { 7, 10, 11, 12, 13 };
	uint32_t st, flat[512], want[512];
	for (unsigned v = 0; v < 5; v++) {
		char what[80];
		sceAgcInit_0090(&st, k_version[v]);
		sceAgcGetDefaultCxStateFlat(flat, sizeof flat);
		uint32_t n;
		const uint32_t *r = bank_regs(sceAgcGetRegisterDefaults2(k_version[v]), 0, &n);
		memset(want, 0, sizeof want);
		for (uint32_t i = 0; i < n; i++)
			if (r[2 * i] < 512)
				want[r[2 * i]] = r[2 * i + 1];
		snprintf(what, sizeof what, "flat version: %u takes its getter's table", k_version[v]);
		expect(what, memcmp(flat, want, sizeof flat), 0);
	}
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (argc == 2 && !strcmp(argv[1], "flat12")) {
		uint32_t n;
		const uint32_t *a = lookup(sceAgcGetRegisterDefaults2(10), 0xab64b23bu, &n);
		const uint32_t *b = lookup(sceAgcGetRegisterDefaults2(11), 0xab64b23bu, &n);
		expect("flat version: this build's two tables differ", a && b && a[1] != b[1], 1);
		test_flat_version();
		printf("[agc] flat12: %d checks, %d bad\n", g_checks, g_bad);
		return g_bad ? 1 : 0;
	}
	test_ctx_v12();
	test_v7();

	/* sceAgcInit_0090: 0, nothing written, the version recorded */
	uint32_t state = 0x5a5a5a5au;
	expect("init before", ariel_agc_init_version(), -1);
	expect("init 13", sceAgcInit_0090(&state, 13), 0);
	expect("init writes nothing", state, 0x5a5a5a5au);
	expect("init version", ariel_agc_init_version(), 13);
	test_ctx_mem();

	/* the public and internal tables of version 13 = version 11's groups */
	void *pub = sceAgcGetRegisterDefaults2(13), *in = sceAgcGetRegisterDefaults2Internal(13);
	expect("public table", pub != NULL, 1);
	expect("internal table", in != NULL, 1);
	expect("public, same table again", sceAgcGetRegisterDefaults2(13) == pub, 1);
	expect("version 11 = version 13", sceAgcGetRegisterDefaults2(11) == pub, 1);
	expect("public groups", *(uint32_t *)((uint8_t *)pub + 0x38), 137);
	expect("internal groups", *(uint32_t *)((uint8_t *)in + 0x38), 24);
	expect("public: no bank 3", ((uint64_t *)pub)[3], 0);
	/* the register counts at 0x20 (research/clean-room/agc-defaults.md section 5) */
	{
		uint32_t c[4];
		int wb = 0;
		for (unsigned b = 0; b < 4; b++)
			wb += check_bank_walk(pub, agc_defaults_v11_primary, agc_defaults_v11_primary_count, b, &c[b]);
		expect("public: counts 488 162 29 0", c[0] == 488 && c[1] == 162 && c[2] == 29 && c[3] == 0, 1);
		expect("public: each bank one array from bank[b][0], in slot order", wb, 0);
		uint32_t cc;
		expect("walk control: version 10's groups against version 11's bank 0 mismatch",
		       check_bank_walk(pub, agc_defaults_v10_primary, agc_defaults_v10_primary_count, 0, &cc) > 0, 1);
	}
	expect("internal: bank 3 present", ((uint64_t *)in)[3] != 0, 1);
	/* CfTessellationFactorMemory, 0x929fd95d: the second of bank 3's three keys in ascending order, slot 1 */
	{
		const uint8_t *types = *(const uint8_t *const *)((uint8_t *)in + 0x30);
		uint32_t w = 0;
		for (uint32_t i = 0; i < 24; i++)
			if (*(const uint32_t *)(types + 12 * i) == 0x929fd95du)
				w = *(const uint32_t *)(types + 12 * i + 4);
		expect("internal 0x929fd95d type word", w, 1u << 2 | 3u);
	}
	expect("public, every group by its key",
	       check_table("public", pub, agc_defaults_v11_primary, agc_defaults_v11_primary_count, ~0u), 0);
	expect("internal, every group by its key",
	       check_table("internal", in, agc_defaults_v11_internal, agc_defaults_v11_internal_count, ~0u), 0);

	/* version 10 (title B): its own tables, 128 public and 28 internal groups, every one by its key */
	{
		void *p10 = sceAgcGetRegisterDefaults2(10), *i10 = sceAgcGetRegisterDefaults2Internal(10);
		expect("v10: a table of its own", p10 != NULL && p10 != pub, 1);
		expect("v10: same table again", sceAgcGetRegisterDefaults2(10) == p10, 1);
		expect("v10: public groups", *(uint32_t *)((uint8_t *)p10 + 0x38), 128);
		expect("v10: internal groups", *(uint32_t *)((uint8_t *)i10 + 0x38), 28);
		expect("v10: public, every group by its key",
		       check_table("v10 public", p10, agc_defaults_v10_primary, agc_defaults_v10_primary_count, ~0u), 0);
		expect("v10: internal, every group by its key",
		       check_table("v10 internal", i10, agc_defaults_v10_internal, agc_defaults_v10_internal_count, ~0u), 0);
		expect("v11 still 137 groups after v10", *(uint32_t *)((uint8_t *)sceAgcGetRegisterDefaults2(11) + 0x38), 137);

		/* version 12 (title E): the version 10 tables (the module's switch sends 12 to 10's case), walked with 12-byte entries as title E walks
		 * them; title E's 128 public and 28 internal keys are the version 10 tables' keys. Control:
		 * the same tables checked against version 11's data are seen to differ (137 / 24 groups). */
		void *p12 = sceAgcGetRegisterDefaults2(12), *i12 = sceAgcGetRegisterDefaults2Internal(12);
		expect("v12: the version 10 public table", p12 == p10, 1);
		expect("v12: the version 10 internal table", i12 == i10, 1);
		expect("v12: public, every version 10 group by its key",
		       check_table("v12 public", p12, agc_defaults_v10_primary, agc_defaults_v10_primary_count, ~0u), 0);
		expect("v12: internal, every version 10 group by its key",
		       check_table("v12 internal", i12, agc_defaults_v10_internal, agc_defaults_v10_internal_count, ~0u), 0);
		expect("v12 control: version 11's public data is seen to differ",
		       check_table_n("v12 control", p12, agc_defaults_v11_primary, agc_defaults_v11_primary_count, 0, 12) > 0, 1);
		expect("v12 control: version 11's internal data is seen to differ",
		       check_table_n("v12 control", i12, agc_defaults_v11_internal, agc_defaults_v11_internal_count, 0, 12) > 0,
		       1);
		expect("v12: the version 10 internal groups for the preamble",
		       agc_internal_groups(12, &(unsigned){ 0 }) == agc_defaults_v10_internal, 1);
	}

	/* title H: sceAgcInit(8) answers 0 and records 8; sceAgcGetRegisterDefaults() hands out
	 * version 11's public table with 8-byte type entries, a table of its own, the same each time */
	{
		expect("sceAgcInit(8)", sceAgcInit(8), 0);
		expect("sceAgcInit(8): version recorded", ariel_agc_init_version(), 8);
		void *lg = sceAgcGetRegisterDefaults();
		expect("legacy: a table of its own", lg != NULL && lg != pub, 1);
		expect("legacy: same table again", sceAgcGetRegisterDefaults() == lg, 1);
		expect("legacy: 137 groups", *(uint32_t *)((uint8_t *)lg + 0x38), 137);
		expect("legacy: every group by its key, 8-byte entries",
		       check_table_n("legacy", lg, agc_defaults_v11_primary, agc_defaults_v11_primary_count, ~0u, 8), 0);
		uint32_t c0 = 0;
		expect("legacy: H's walk of bank 0", check_bank_walk(lg, agc_defaults_v11_primary,
							       agc_defaults_v11_primary_count, 0, &c0), 0);
		expect("legacy: 488 context registers", c0, 488);
		/* H's walk looks for CB_COLOR0 registers (0x318 and up): CB_COLOR_CONTROL 0x202 found too */
		const uint32_t *w = **(const uint32_t *const *const *)lg;
		int found = 0;
		for (uint32_t i = 0; i < c0; i++)
			found += w[2 * i] == 0x202u && w[2 * i + 1] == 0x00cc0010u;
		expect("legacy: CB_COLOR_CONTROL in the walk", found, 1);
		/* control: read with the 12-byte stride the 8-byte entries are not found */
		int s12 = check_table_n("stride control", lg, agc_defaults_v11_primary, agc_defaults_v11_primary_count, 0, 12);
		g_checks++;
		if (s12 == 0) {
			printf("[bad] control: the 12-byte stride on the 8-byte table gave %d mismatches\n", s12);
			g_bad++;
		} else {
			printf("[agc] control: the 12-byte stride on the legacy table is seen (%d mismatches)\n", s12);
		}
		expect("sceAgcInit_0090(13) again", sceAgcInit_0090(&state, 13), 0);
	}

	/* values a second source holds too (Kyty 4733b7e Graphics.cpp g_cx_reg_info1, version 8, MIT:
	 * the same key and value): CB_COLOR_CONTROL, DB_ALPHA_TO_MASK */
	const uint32_t *r = lookup(pub, 0xE24F806Du, NULL);
	expect("CB_COLOR_CONTROL group", r && r[0] == 0x202 && r[1] == 0x00cc0010u, 1);
	r = lookup(pub, 0xBB513B98u, NULL);
	expect("DB_ALPHA_TO_MASK group", r && r[1] == 0x0000aa00u, 1);
	/* the key title A looks up at eboot.bin+0x3a489f */
	uint32_t at = 0;
	r = lookup(pub, 0xA20EFC70u, &at);
	expect("title A's key 0xa20efc70 present", r != NULL, 1);
	if (r)
		printf("[agc] key 0xa20efc70: type %u, first register %#x = %#x\n", at, r[0], r[1]);
	expect("an absent key -> the title's sentinel path", lookup(pub, 0x12345678u, NULL) == NULL, 1);

	/* sceAgcGetIsTrinityMode: libkernel's answer as one byte, also returned */
	uint8_t flag[2] = { 0xff, 0xee };
	expect("trinity, base console: result", sceAgcGetIsTrinityMode(flag), 0);
	expect("trinity, base console: byte", flag[0], 0);
	expect("trinity: only one byte written", flag[1], 0xee);
	g_trinity = 1;
	expect("trinity mode: result", sceAgcGetIsTrinityMode(flag), 1);
	expect("trinity mode: byte", flag[0], 1);
	g_trinity = 0;

	/* sceAgcSuspendPoint: no suspend in Ariel, answers 0 */
	expect("suspend point answers 0", sceAgcSuspendPoint(), 0);

	/* other versions stop the run (no table in Ariel) */
	expect("version 6 stops", stops_for(sceAgcGetRegisterDefaults2, 6), 7);
	expect("internal version 6 stops", stops_for(sceAgcGetRegisterDefaults2Internal, 6), 7);
	expect("version 8 stops", stops_for(sceAgcGetRegisterDefaults2, 8), 7);
	expect("version 9 stops", stops_for(sceAgcGetRegisterDefaults2, 9), 7);
	expect("internal version 9 stops", stops_for(sceAgcGetRegisterDefaults2Internal, 9), 7);
	expect("version 14 stops", stops_for(sceAgcGetRegisterDefaults2, 14), 7);
	expect("internal version 8 stops", stops_for(sceAgcGetRegisterDefaults2Internal, 8), 7);

	/* control: the same comparison with one register's expected value changed must fail */
	int ctl = check_table("control", pub, agc_defaults_v11_primary, agc_defaults_v11_primary_count, 0x202);
	g_checks++;
	if (ctl != 1) {
		printf("[bad] control: a changed value gave %d mismatches, want 1\n", ctl);
		g_bad++;
	} else {
		printf("[agc] control: a changed expected value is seen (1 mismatch)\n");
	}

	/* sceAgcGetDefaultCxStateFlat (version 13 recorded above: the version 11 public table's context
	 * bank, offsets below 512): 0x001 = 0x11000102 (DB_COUNT_CONTROL) and 0x1e0 = 0x20010001
	 * (CB_BLEND0_CONTROL); 0x087 is the context's PA_SC_CLIPRECT_1_BR, 0x20002000, not the SH bank's
	 * SPI_SHADER_PGM_RSRC3_GS, 0x0000ffff, at the same offset (a fill from every bank would take it: the
	 * control); 0x202 lies past the 512 dwords; only size bytes copied */
	{
		uint32_t flat[513];
		memset(flat, 0xcc, sizeof flat);
		expect("flat cx state: answers 0", sceAgcGetDefaultCxStateFlat(flat, 2048), 0);
		expect("flat cx state: 0x001 and 0x1e0", flat[1] == 0x11000102u && flat[0x1e0] == 0x20010001u, 1);
		expect("flat cx state control: the SH bank's 0x087 not taken", flat[0x87], 0x20002000u);

		expect("flat cx state: 2048 bytes, no more", flat[512], 0xccccccccu);
		memset(flat, 0xcc, sizeof flat);
		sceAgcGetDefaultCxStateFlat(flat, 8);
		expect("flat cx state: 8 bytes copied", flat[2] == 0xccccccccu && flat[1] != 0xccccccccu, 1);
	}

	test_flat_version();
	test_data();
	test_semaphores();

	printf("[agc] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}

/* which: 0 a registration of (memory, size), 1 a label lookup into a null pointer */
static int semaphore_stops(int which, void *memory, uint64_t size)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		if (which == 0)
			sceAgcSetAmmSemaphoreMemory(memory, size);
		else
			sceAgcGetSemaphoreLabel(0, NULL);
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

/* ---- semaphore memory (research/clean-room/lot5.md section 6) ----
 * A registration lasts as long as its process, so each group of cases runs in a child of its own
 * (sem_child), whose counts come back in a page both share. The memory is 7 units of 0x4000 bytes;
 * a registration takes some of the middle ones and the rest show a write that went too far. */
enum { SEM_UNIT = 0x4000, SEM_UNITS = 7 };
#define SEM_BAD_ALIGN ((int)0x8A6C0002)
#define SEM_BAD_RANGE ((int)0x8A6C000B)
#define SEM_TWICE     ((int)0x8A6C0048)
#define SEM_NOTHING   ((int)0x8A6C0049)
static uint8_t g_sem_mem[SEM_UNITS * SEM_UNIT] __attribute__((aligned(0x4000)));

static uint8_t sem_ink(size_t i) { return (uint8_t)(i % 253 + 2); }    /* never 0; 253 is no divisor of a unit */
static void sem_paint(void)
{
	for (size_t i = 0; i < sizeof g_sem_mem; i++)
		g_sem_mem[i] = sem_ink(i);
}
/* bytes of [from, to) that are not the ink */
static size_t sem_touched(size_t from, size_t to)
{
	size_t n = 0;
	for (size_t i = from; i < to; i++)
		n += g_sem_mem[i] != sem_ink(i);
	return n;
}

static void sem_child(const char *what, void (*cases)(void))
{
	int *count = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		g_checks = g_bad = 0;
		sem_paint();
		cases();
		count[0] = g_checks, count[1] = g_bad;
		fflush(stdout);
		_exit(33);
	}
	int st = 0;
	waitpid(p, &st, 0);
	expect(what, WIFEXITED(st) ? WEXITSTATUS(st) : -1, 33);
	g_checks += count[0], g_bad += count[1];
	munmap(count, 4096);
}

/* the arguments refused, with nothing registered; then the AMM registration and its labels */
static void sem_amm(void)
{
	uint8_t *mem = g_sem_mem + 2 * SEM_UNIT;
	void *const mark = &g_checks;
	void *label = mark;
	expect("sem: a label with nothing registered", sceAgcGetSemaphoreLabel(5, &label), SEM_NOTHING);
	expect("sem: ... leaves the output", label == mark, 1);
	expect("sem: ... the pointer not looked at", sceAgcGetSemaphoreLabel(0, NULL), SEM_NOTHING);

	expect("sem: AMM, size not a multiple", sceAgcSetAmmSemaphoreMemory(mem, SEM_UNIT + 0x2000), SEM_BAD_ALIGN);
	expect("sem: non-AMM, size not a multiple", sceAgcSetSemaphoreMemory(mem, 32), SEM_BAD_ALIGN);
	expect("sem: AMM, memory not aligned", sceAgcSetAmmSemaphoreMemory(mem + 0x1000, SEM_UNIT), SEM_BAD_ALIGN);
	expect("sem: non-AMM, memory not aligned", sceAgcSetSemaphoreMemory(mem + 32, SEM_UNIT), SEM_BAD_ALIGN);
	expect("sem: non-AMM above the limit", sceAgcSetSemaphoreMemory(mem, 0x40004000), SEM_BAD_RANGE);
	/* the edge of the limit is told by the condition after it: no gigabyte is cleared here */
	expect("sem: the limit itself passes on", sceAgcSetSemaphoreMemory(mem + 32, 0x40000000), SEM_BAD_ALIGN);
	expect("sem: no limit on the AMM call", sceAgcSetAmmSemaphoreMemory(mem + 32, 0x40004000), SEM_BAD_ALIGN);
	expect("sem: the size's multiple before the limit", sceAgcSetSemaphoreMemory(mem, 0x40000020), SEM_BAD_ALIGN);
	expect("sem: the limit before the memory's alignment", sceAgcSetSemaphoreMemory(mem + 32, 0x7FFFC000),
	       SEM_BAD_RANGE);
	expect("sem: a refusal writes nothing", (long long)sem_touched(0, sizeof g_sem_mem), 0);
	expect("sem: ... and registers nothing", sceAgcGetSemaphoreLabel(0, &label), SEM_NOTHING);

	expect("sem: an empty registration", sceAgcSetAmmSemaphoreMemory(mem, 0), 0);
	expect("sem: an empty one with no memory", sceAgcSetSemaphoreMemory(NULL, 0), 0);
	expect("sem: an empty registration is not kept", sceAgcGetSemaphoreLabel(0, &label), SEM_NOTHING);
	expect("sem: null memory with a size stops", semaphore_stops(0, NULL, 2 * SEM_UNIT), 7);
	expect("sem: a range past the address space stops",
	       semaphore_stops(0, (void *)(uintptr_t)-(intptr_t)SEM_UNIT, 3 * SEM_UNIT), 7);
	expect("sem: a range that ends at 2^64 stops",
	       semaphore_stops(0, (void *)(uintptr_t)-(intptr_t)SEM_UNIT, SEM_UNIT), 7);

	/* three units: 1536 labels */
	const size_t first = 2 * SEM_UNIT, end = 5 * SEM_UNIT;
	expect("sem: the AMM registration, after the empty ones", sceAgcSetAmmSemaphoreMemory(mem, 3 * SEM_UNIT), 0);
	size_t left = 0;
	for (size_t i = first; i < end; i++)
		left += g_sem_mem[i] != 0;
	expect("sem: every byte of the range zeroed", (long long)left, 0);
	expect("sem: nothing zeroed before it", (long long)sem_touched(0, first), 0);
	expect("sem: nothing zeroed past it", (long long)sem_touched(end, sizeof g_sem_mem), 0);

	static const uint32_t k_index[] = { 0, 1, 611, 1535 };
	for (size_t i = 0; i < sizeof k_index / sizeof k_index[0]; i++) {
		label = mark;
		expect("sem: a label", sceAgcGetSemaphoreLabel(k_index[i], &label), 0);
		expect("sem: labels are 32 bytes apart", (long long)((uint8_t *)label - mem), 32ll * k_index[i]);
	}
	label = mark;
	expect("sem: the index past the last", sceAgcGetSemaphoreLabel(1536, &label), SEM_BAD_RANGE);
	expect("sem: the largest index", sceAgcGetSemaphoreLabel(UINT32_MAX, &label), SEM_BAD_RANGE);
	expect("sem: a refused label leaves the output", label == mark, 1);
	expect("sem: a refused index into null is only refused", sceAgcGetSemaphoreLabel(1536, NULL), SEM_BAD_RANGE);
	expect("sem: a label into null stops", semaphore_stops(1, NULL, 0), 7);

	/* registered: every later registration has the one answer, whatever is wrong with it */
	sem_paint();
	expect("sem: a second AMM registration", sceAgcSetAmmSemaphoreMemory(g_sem_mem, SEM_UNIT), SEM_TWICE);
	expect("sem: a second one by the other call", sceAgcSetSemaphoreMemory(g_sem_mem, SEM_UNIT), SEM_TWICE);
	expect("sem: taken before the size's multiple", sceAgcSetAmmSemaphoreMemory(mem, 48), SEM_TWICE);
	expect("sem: taken before the limit", sceAgcSetSemaphoreMemory(mem, 0x80000000), SEM_TWICE);
	expect("sem: taken before an empty one", sceAgcSetSemaphoreMemory(NULL, 0), SEM_TWICE);
	expect("sem: a refused second one writes nothing", (long long)sem_touched(0, sizeof g_sem_mem), 0);
	expect("sem: the first range stays", sceAgcGetSemaphoreLabel(1535, &label) == 0 &&
	       (uint8_t *)label == mem + 1535 * 32, 1);
}

/* the other call registers too: one unit, 512 labels */
static void sem_plain(void)
{
	uint8_t *mem = g_sem_mem + 5 * SEM_UNIT;
	void *label = NULL;
	expect("sem: the non-AMM registration", sceAgcSetSemaphoreMemory(mem, SEM_UNIT), 0);
	expect("sem: its memory zeroed, no more", mem[0] == 0 && mem[SEM_UNIT - 1] == 0 &&
	       !sem_touched(0, 5 * SEM_UNIT) && !sem_touched(6 * SEM_UNIT, sizeof g_sem_mem), 1);
	expect("sem: its last label", sceAgcGetSemaphoreLabel(511, &label) == 0 && (uint8_t *)label == mem + 511 * 32, 1);
	expect("sem: its first refused index", sceAgcGetSemaphoreLabel(512, &label), SEM_BAD_RANGE);
	expect("sem: an AMM one after it", sceAgcSetAmmSemaphoreMemory(g_sem_mem, SEM_UNIT), SEM_TWICE);
}

/* seven threads, each with a unit of its own: one wins and its memory is the one registered */
static pthread_barrier_t g_sem_gate;
static int g_sem_said[SEM_UNITS];
static void *sem_racer(void *arg)
{
	size_t k = (size_t)(uintptr_t)arg;
	pthread_barrier_wait(&g_sem_gate);
	g_sem_said[k] = (k & 1 ? sceAgcSetSemaphoreMemory : sceAgcSetAmmSemaphoreMemory)(g_sem_mem + k * SEM_UNIT, SEM_UNIT);
	return NULL;
}
static void sem_race(void)
{
	pthread_t t[SEM_UNITS];
	pthread_barrier_init(&g_sem_gate, NULL, SEM_UNITS);
	for (size_t k = 0; k < SEM_UNITS; k++)
		pthread_create(&t[k], NULL, sem_racer, (void *)(uintptr_t)k);
	size_t won = 0, lost = 0, winner = 0;
	for (size_t k = 0; k < SEM_UNITS; k++) {
		pthread_join(t[k], NULL);
		if (g_sem_said[k] == 0)
			won++, winner = k;
		lost += g_sem_said[k] == SEM_TWICE;
	}
	void *label = NULL;
	expect("sem: seven at once: one registers", won == 1 && lost == SEM_UNITS - 1, 1);
	expect("sem: ... and the range is its own", sceAgcGetSemaphoreLabel(0, &label) == 0 &&
	       (uint8_t *)label == g_sem_mem + winner * SEM_UNIT, 1);
}

static void test_semaphores(void)
{
	sem_child("sem: the AMM call's cases ran to their end", sem_amm);
	sem_child("sem: the other call's cases ran to their end", sem_plain);
	sem_child("sem: the race ran to its end", sem_race);
}
