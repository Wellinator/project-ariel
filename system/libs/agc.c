// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceAgc's initialisation, the register defaults it hands to a title, the
 * context-state list and the semaphore memory. The register defaults: research/clean-room/agc-defaults.md;
 * the groups themselves: agc_regdefs.c, which are not the console's measured data.
 *
 * sceAgcInit(version) and sceAgcInit_0090(state, version) answer 0 and record the version: title A calls
 * the second with 13 (eboot.bin+0x3a4954), title H the first with 8 and takes anything but 0 as a
 * failure (eboot.bin+0x27177f).
 *
 * sceAgcGetRegisterDefaults2(version) hands out the public table, ...2Internal(version) the internal
 * one. Versions 10 and 12 take one set of groups and 11 and 13 the other, after the keys the titles
 * look up (agc_defaults.h agc_defaults_data()); any other version stops the run by name. A table is built
 * once and never freed, so two calls for the same data give the same pointer and a title may keep
 * pointers into it. A table is 0x40 bytes (title A's walk, eboot.bin+0x3a489d and +0x3a20e0; Kyty
 * 4733b7e Graphics.cpp:766-775):
 *   0x00  pointer[4]  per bank, the array of group pointers; NULL when the bank has no group
 *   0x20  u32[4]      per bank, the number of registers in all its groups
 *   0x30  pointer     the type entries
 *   0x38  u32         the number of type entries
 * A type entry is {key, slot << 2 | bank, 0}; a title masks the slot with 0x3fc, so a bank has at most
 * 256 groups. A group is an array of {offset, value}, the offset in dwords from the bank's base: bank 0
 * context (0x28000), 1 SH (0xB000), 2 uconfig (0x30000), 3 config (0x8000; no title reads it and Ariel
 * never sends it). A title that does not find a key goes on with offset and value 0xffffffff
 * (eboot.bin+0x3a2200), which later reach the GPU as a register: so no key a title asks for is left out.
 *
 * sceAgcGetRegisterDefaults() is version 11's public table with 8-byte type entries {key, slot << 2 |
 * bank}. Title H walks its bank 0 as one array of counts[0] registers (eboot.bin+0x274310), so a bank's
 * groups lie one after another in memory, in slot order.
 */
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "agc_defaults.h"
#include "agc_private.h"
#include "process.h"

struct agc_defaults_table {             /* what the title reads (layout above) */
	const struct agc_reg *const *bank[4];
	uint32_t counts[4];             /* the registers in each bank */
	const uint32_t *types;
	uint32_t count;
	uint32_t pad;
};
_Static_assert(sizeof(struct agc_defaults_table) == 0x40, "table header");
_Static_assert(__builtin_offsetof(struct agc_defaults_table, types) == 0x30, "types");
_Static_assert(__builtin_offsetof(struct agc_defaults_table, count) == 0x38, "count");

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static struct agc_defaults_table *g_table[2][2];   /* [version 10][internal] */
static struct agc_defaults_table *g_legacy;        /* sceAgcGetRegisterDefaults' */
static uint32_t g_init_version;
static int g_inited;

/* Builds one table in memory of its own (the title may read every byte of it, never a const
 * section's neighbour): each bank's groups one after another in slot order, the type entries
 * `stride` words long (3: {key, word, 0}; 2: {key, word}). Returns NULL when out of memory, or when
 * the data cannot be laid out so (a slot past the 8-bit field, two groups in one slot). */
static struct agc_defaults_table *build(const struct agc_def_group *g, unsigned n, unsigned stride)
{
	unsigned slots[4] = { 0 }, nregs = 0;
	for (unsigned i = 0; i < n; i++) {
		if (g[i].space > 3 || g[i].index >= 0x100)     /* the slot field is 8 bits wide */
			return NULL;
		if (g[i].index + 1u > slots[g[i].space])
			slots[g[i].space] = g[i].index + 1u;
		nregs += g[i].count;
	}
	size_t bytes = sizeof(struct agc_defaults_table) + (size_t)(slots[0] + slots[1] + slots[2] + slots[3]) * 8 +
		(size_t)n * 4 * stride + 4 + (size_t)nregs * sizeof(struct agc_reg);
	uint8_t *mem = calloc(1, bytes);
	if (!mem)
		return NULL;
	struct agc_defaults_table *t = (struct agc_defaults_table *)mem;
	const struct agc_reg **ptrs = (const struct agc_reg **)(mem + sizeof *t);
	for (unsigned s = 0; s < 4; s++) {
		t->bank[s] = slots[s] ? (const struct agc_reg *const *)ptrs : NULL;
		ptrs += slots[s];
	}
	uint32_t *types = (uint32_t *)ptrs;
	struct agc_reg *regs = (struct agc_reg *)(((uintptr_t)(types + stride * n) + 7) & ~(uintptr_t)7);
	for (unsigned s = 0; s < 4; s++)
		for (unsigned slot = 0; slot < slots[s]; slot++)
			for (unsigned i = 0; i < n; i++) {
				if (g[i].space != s || g[i].index != slot)
					continue;
				const struct agc_reg **p = &((const struct agc_reg **)t->bank[s])[slot];
				if (*p) {
					free(mem);
					return NULL;
				}
				*p = regs;
				memcpy(regs, g[i].regs, g[i].count * sizeof *regs);
				regs += g[i].count;
				t->counts[s] += g[i].count;
			}
	for (unsigned i = 0; i < n; i++) {
		types[stride * i] = g[i].hash;
		types[stride * i + 1] = (uint32_t)g[i].index << 2 | g[i].space;
		if (stride == 3)
			types[stride * i + 2] = 0;
	}
	t->types = types;
	t->count = n;
	return t;
}

/* the table of the version 10 (1) or 11 (0) data, built once; called with g_lock held */
static struct agc_defaults_table *table_of(int v10, int internal)
{
	if (!g_table[v10][internal]) {
		if (v10)
			g_table[1][internal] = internal ? build(agc_defaults_v10_internal, agc_defaults_v10_internal_count, 3)
							: build(agc_defaults_v10_primary, agc_defaults_v10_primary_count, 3);
		else
			g_table[0][internal] = internal ? build(agc_defaults_v11_internal, agc_defaults_v11_internal_count, 3)
							: build(agc_defaults_v11_primary, agc_defaults_v11_primary_count, 3);
	}
	return g_table[v10][internal];
}

static void *defaults(uint32_t version, int internal)
{
	const int data = agc_defaults_data((int)version);
	if (data != 10 && data != 11) {         /* version 8 has no public table */
		char why[96];
		snprintf(why, sizeof why, "sceAgcGetRegisterDefaults2%s: no table for version %u in Ariel\n",
			 internal ? "Internal" : "", version);
		ariel_stop(why);
	}
	pthread_mutex_lock(&g_lock);
	void *t = table_of(data == 10, internal);
	pthread_mutex_unlock(&g_lock);
	if (!t)
		ariel_stop("sceAgcGetRegisterDefaults2: the table cannot be built\n");
	return t;
}

/*
 * The context-state memory (agc_private.h struct agc_ctx_mem; sdk/PROPOSAL-context-state.md C-A;
 * research/libSceAgc-spec/context-state-op-and-board.md). The libSceAgc module of title D's dump,
 * common initializer, run by both sceAgcInit and sceAgcInit_0090, once: the 8-byte
 * label from the library's own GPU-visible pool, set to {0, 1}, and the 0x2000-byte
 * list (record bank 0): sceAgcGetRegisterDefaults2(version)'s context bank,
 * then sceAgcGetRegisterDefaults2Internal(version)'s overriding by offset, sorted by offset, the
 * count the populated entries. Nothing is lazy there, nor here. Only the first initialisation's
 * list is published: a later sceAgcInit with another version leaves it.
 *
 * Versions below 11 and 12: after the list is built, when libkernel's
 * sceKernelIsTrinityMode() (NID tU5e3f9gSiU) answers non-zero in its
 * low byte, the pair of offset 0x212 takes the value 0x2400; with no such pair the module prints
 * "[libSceAgc] Default context state is incomplete. CxDepthEqaaControl::NumPsIterSamples will not
 * work." (puts) and leaves the list. Versions 11 and above but 12 are never patched. Ariel's
 * sceKernelIsTrinityMode answers 0 (kernel_time.c, the base console), so no list is patched in a
 * run; the rule is here for a trinity answer (ariel_agc_ctx_trinity_patch). Ariel builds the list
 * for 11, 12 and 13 (12 from the version 10 tables, the ones sceAgcGetRegisterDefaults2{,Internal}
 * hand out for it); for 10 and below, and for a version with no table here, it builds none, so the
 * operations that load it (0 and 3) stop by name (agc_cb.c); the label is still set up. Titles B
 * (10) and H (8) do not call the operation.
 *
 * An offset may appear more than once in a bank (0xdb, 0x1e0 and 0x2af in the public ones): the later in
 * bank order is kept, the rule the internal bank's override follows (the module's own order within a bank
 * was not read to that detail). Ariel's data gives such an offset one value everywhere, so the order
 * does not matter (tools/agc_regdefs.py checks it).
 */
int ariel_agc_ctx_list(const struct agc_reg *pub, uint32_t npub, const struct agc_reg *in, uint32_t nin,
		       uint32_t *out)
{
	static uint32_t val[AGC_CTX_LIST_MAX];
	static uint8_t have[AGC_CTX_LIST_MAX];
	memset(have, 0, sizeof have);
	for (uint32_t k = 0; k < npub + nin; k++) {
		const struct agc_reg *r = k < npub ? &pub[k] : &in[k - npub];
		if (r->offset >= AGC_CTX_LIST_MAX)
			return -1;
		val[r->offset] = r->value;
		have[r->offset] = 1;
	}
	int n = 0;
	for (uint32_t off = 0; off < AGC_CTX_LIST_MAX; off++)
		if (have[off]) {
			out[2 * n] = off;
			out[2 * n + 1] = val[off];
			n++;
		}
	return n;
}

/* AGC_CTX_MUTATION (test builds only, system/Makefile): 0 in every real build; 1..5 each break one
 * rule of the trinity patch (1 no version gate, 2 no trinity call, 3 the offset, 4 the value, 5 the
 * whole answer instead of its low byte), and test_agc must fail on each */
#ifndef AGC_CTX_MUTATION
#define AGC_CTX_MUTATION 0
#endif
#define CTX_MUT(k) (AGC_CTX_MUTATION == (k))

int ariel_agc_ctx_trinity_patch(uint32_t *list, uint32_t n)
{
	for (uint32_t i = 0; i < n; i++)
		if (list[2 * i] == (CTX_MUT(3) ? 0x213u : 0x212u)) {
			list[2 * i + 1] = CTX_MUT(4) ? 0x2401u : 0x2400u;
			return 1;
		}
	return 0;
}

int sceKernelIsTrinityMode(void);

/* the module's gate: version 12 or below 11, and the answer's low byte */
static bool ctx_trinity_gate(uint32_t version)
{
	if (!CTX_MUT(1) && !(version == 12 || version < 11))
		return false;
	if (CTX_MUT(2))
		return false;
	int t = sceKernelIsTrinityMode();
	return CTX_MUT(5) ? t != 0 : (uint8_t)t != 0;
}

/* called with g_lock held, at the first initialisation only */
static void ctx_mem_init(uint32_t version)
{
	const struct agc_gpu_ops *g = ariel_agc_gpu();
	uint64_t lva, sva = 0;
	void *lcpu, *scpu = NULL;
	char why[200];
	if (!g->lib_mem)
		ariel_stop("sceAgcInit: no GPU memory for the library's context-state label and list\n");
	int r = g->lib_mem(8, true, &lva, &lcpu);
	bool list = version == 11 || version == 12 || version == 13;
	int v10 = agc_defaults_data((int)version) == 10;
	if (!r && list)
		r = g->lib_mem(AGC_CTX_LIST_MAX * 8u, false, &sva, &scpu);
	if (r) {
		snprintf(why, sizeof why, "sceAgcInit: the library's context-state memory (the label and the defaults "
			 "list) could not be allocated (%d: no device or no room)\n", r);
		ariel_stop(why);
	}
	volatile uint32_t *label = lcpu;
	label[0] = 0;
	label[1] = 1;
	struct agc_ctx_mem *m = &ariel_agc_ctx;
	m->version = version;
	m->label_va = lva;
	m->label_cpu = label;
	if (list) {
		/* the two tables' context banks as sceAgcGetRegisterDefaults2{,Internal} hand them out
		 * (bank 0, counts[0] registers one after another in slot order: build() above) */
		struct agc_defaults_table *pub = table_of(v10, 0), *in = table_of(v10, 1);
		int n = pub && in ? ariel_agc_ctx_list(pub->bank[0] ? pub->bank[0][0] : NULL, pub->counts[0],
							 in->bank[0] ? in->bank[0][0] : NULL, in->counts[0], scpu) : -1;
		if (n < 0)
			ariel_stop("sceAgcInit: the context defaults list cannot be built (a table, or an offset past "
				   "0x3ff)\n");
		if (ctx_trinity_gate(version) && !ariel_agc_ctx_trinity_patch(scpu, (uint32_t)n))
			puts("[libSceAgc] Default context state is incomplete. CxDepthEqaaControl::NumPsIterSamples "
			     "will not work.");
		m->list_va = sva;
		m->list_cpu = scpu;
		m->count = (uint32_t)n;
		printf("[agc] context-state memory: label at %#llx {0, 1}, defaults list of version %u at %#llx, %u "
		       "pairs\n", (unsigned long long)lva, version, (unsigned long long)sva, (unsigned)n);
	} else
		printf("[agc] context-state memory: label at %#llx {0, 1}; no defaults list for version %u (operations 0 "
		       "and 3 stop)\n", (unsigned long long)lva, version);
	__atomic_store_n(&m->ready, true, __ATOMIC_RELEASE);
}

static void record_init(uint32_t version)
{
	pthread_mutex_lock(&g_lock);
	if (!g_inited)
		ctx_mem_init(version);
	g_init_version = version;
	g_inited = 1;
	pthread_mutex_unlock(&g_lock);
}

int sceAgcInit(uint32_t version)
{
	ARIEL_CALL("%u", version);
	record_init(version);
	return 0;
}

int sceAgcInit_0090(uint32_t *state, uint32_t version)
{
	ARIEL_CALL("%p, %u", (void *)state, version);
	if (!state) {
		static unsigned noted;
		if (noted++ < 4)
			printf("[agc] sceAgcInit_0090: null state; noted, continuing\n");
	}
	record_init(version);
	return 0;
}

void *sceAgcGetRegisterDefaults(void)
{
	ARIEL_CALL("%s", "");
	pthread_mutex_lock(&g_lock);
	if (!g_legacy)
		g_legacy = build(agc_defaults_v11_primary, agc_defaults_v11_primary_count, 2);
	void *t = g_legacy;
	pthread_mutex_unlock(&g_lock);
	if (!t)
		ariel_stop("sceAgcGetRegisterDefaults: the table cannot be built\n");
	return t;
}

void *sceAgcGetRegisterDefaults2(uint32_t version)
{
	ARIEL_CALL("%u", version);
	return defaults(version, 0);
}

void *sceAgcGetRegisterDefaults2Internal(uint32_t version)
{
	ARIEL_CALL("%u", version);
	return defaults(version, 1);
}

/* sceAgcGetIsTrinityMode(flag): stores libkernel's sceKernelIsTrinityMode() as one byte through the
 * pointer and returns it (AnyPS5 docs/dev/debt/libSceAgc.md:19, read from the SDK 9.04 library's
 * code, level 3: no error path, a null pointer faults there). Title A passes a static byte
 * (eboot.bin+0x3a49b7), ignores the result and reads the byte back as `flag != 0`
 * (eboot.bin+0x3a49d0). Ariel's sceKernelIsTrinityMode is 0 (kernel_time.c): the base console. */
int sceKernelIsTrinityMode(void);
int sceAgcGetIsTrinityMode(uint8_t *flag)
{
	ARIEL_CALL("%p", (void *)flag);
	uint8_t v = (uint8_t)sceKernelIsTrinityMode();
	if (!flag) {
		static unsigned noted;
		if (noted++ < 4)
			printf("[agc] sceAgcGetIsTrinityMode: null pointer; answering %u without writing\n", v);
		return v;
	}
	*flag = v;
	return v;
}

/* sceAgcSuspendPoint(): the point where the title lets the system suspend it (prosper hle_agc.cpp,
 * NID h9z6+0hEydk: "the TRC R5089 GPU suspend point", no out-parameters, no state the title sees;
 * AnyPS5 Misc/src/Suspend.cpp: the driver's suspend point, then 0; Kyty Graphics.cpp: 0). Ariel
 * has no suspend and resume (the title runs until it exits): it answers 0. Title A calls it from
 * eboot.bin+0x11b3e38 after recording its first frame's work. */
int sceAgcSuspendPoint(void)
{
	ARIEL_CALL_HOT("%s", "");
	return 0;
}

/* sceAgcDebugRaiseException(exceptionId): AnyPS5 Misc/src/Debug.cpp:16 logs the id and answers 0; no
 * other source and no console row. On a console it presumably reaches a debugger; Ariel has none:
 * it logs the id and answers 0, as AnyPS5 (not measured). */
int sceAgcDebugRaiseException(uint32_t exceptionId)
{
	ARIEL_CALL("%#x", exceptionId);
	printf("[agc] sceAgcDebugRaiseException %#x (no debugger: logged, answered 0)\n", exceptionId);
	return 0;
}

/*
 * sceAgcGetDefaultCxStateFlat(outState, size): the default context state as a flat array of 512
 * dwords (2048 bytes), dword n the default of context register n, the rest 0; min(size, 2048)
 * bytes copied; 0 answered. AnyPS5 Command/src/RegisterDefaults.cpp:57-80,132-141 is the only
 * source (level 2, not measured): it fills the array from version 8's public table, every bank,
 * every offset below 512. Ariel carries no version 8 public table: it takes the one the recorded
 * version's getter hands out (agc_defaults_data(); version 11's when that version has none) and its
 * context bank only (bank 0; the SH and uconfig banks' offsets are in other register spaces). A null
 * pointer stops (AnyPS5 answers 0x80890001; no console row).
 *
 * AGC_FLAT_MUTATION (test builds only, system/Makefile): 0 in every real build; 1 gives version 12
 * version 11's data. The two flat states are equal in the real data, so system/test_agc.c sees it with
 * data made to differ.
 */
#ifndef AGC_FLAT_MUTATION
#define AGC_FLAT_MUTATION 0
#endif
int sceAgcGetDefaultCxStateFlat(void *outState, uint32_t size)
{
	ARIEL_CALL("%p, %u", outState, size);
	if (!outState) {
		static unsigned noted;
		if (noted++ < 4)
			printf("[agc] sceAgcGetDefaultCxStateFlat: null pointer; answering 0\n");
		return 0;
	}
	uint32_t flat[512] = { 0 };
	int v10 = agc_defaults_data(ariel_agc_init_version()) == 10 && !(AGC_FLAT_MUTATION == 1 && g_init_version == 12);
	const struct agc_def_group *g = v10 ? agc_defaults_v10_primary : agc_defaults_v11_primary;
	unsigned n = v10 ? agc_defaults_v10_primary_count : agc_defaults_v11_primary_count;
	for (unsigned i = 0; i < n; i++)
		if (g[i].space == 0)
			for (unsigned k = 0; k < g[i].count; k++)
				if (g[i].regs[k].offset < 512u)
					flat[g[i].regs[k].offset] = g[i].regs[k].value;
	memcpy(outState, flat, size < sizeof flat ? size : sizeof flat);
	return 0;
}

/* for the tests: the version sceAgcInit_0090 recorded, or -1 */
int ariel_agc_init_version(void)
{
	return g_inited ? (int)g_init_version : -1;
}

/* ---- semaphore memory (research/clean-room/lot5.md section 6) ----
 * The titles' job managers (libSceJobManager, titles A and C) register one range of memory, take
 * 32-byte labels out of it by index and hand them to sceAgcAcbMemSemaphore; they give up on any label
 * answer but 0. The codes, their order and the clearing are a reading of the firmware by one emulator's
 * note (rank 4, not measured).
 *
 * One range per process, whichever of the two calls registers it, and nothing takes it back: so a
 * lookup needs no lock. `taken` is set last, and base and labels never change after it.
 *
 * Two steps of the firmware are missing: it asks libkernel to check the range and tells the driver
 * about it. What either answers when it refuses is unknown (docs/PS5-ALIGNMENT.md, "The semaphore
 * memory registration skips two firmware steps").
 *
 * AGC_SEM_MUTATION (test builds only, system/Makefile): 0 in every real build. Each value breaks one
 * rule and system/test_agc.c must fail in the check that names it: 1 one byte more zeroed, 2 one byte
 * fewer, 3 the memory's alignment checked before the limit, 4 the limit on both calls, 5 labels 64 bytes
 * apart, 6 the index bound off by one, 7 an empty registration kept. */
#ifndef AGC_SEM_MUTATION
#define AGC_SEM_MUTATION 0
#endif
#define AGC_ERROR_SEM_UNALIGNED  ((int)0x8A6C0002u)
#define AGC_ERROR_SEM_RANGE      ((int)0x8A6C000Bu)   /* a size or an index too large */
#define AGC_ERROR_SEM_TAKEN      ((int)0x8A6C0048u)
#define AGC_ERROR_SEM_NONE       ((int)0x8A6C0049u)
#define AGC_SEM_UNIT             0x4000u
#define AGC_SEM_MAX              0x40000000ull        /* sceAgcSetSemaphoreMemory only */
#define AGC_SEM_LABEL            32u

static struct {
	pthread_mutex_t lock;                   /* one registration at a time */
	_Atomic int taken;
	uint8_t *base;
	uint64_t labels;
} g_sem = { .lock = PTHREAD_MUTEX_INITIALIZER };

/* the answer to a registration's arguments, the first condition that applies; the lock held */
static int sem_refusal(uint64_t memory, uint64_t size, uint64_t max)
{
	if (g_sem.taken)
		return AGC_ERROR_SEM_TAKEN;
	if (size % AGC_SEM_UNIT)
		return AGC_ERROR_SEM_UNALIGNED;
	if (AGC_SEM_MUTATION == 3 && memory % AGC_SEM_UNIT)
		return AGC_ERROR_SEM_UNALIGNED;
	if (size > max)
		return AGC_ERROR_SEM_RANGE;
	return memory % AGC_SEM_UNIT ? AGC_ERROR_SEM_UNALIGNED : 0;
}

static int sem_register(const char *fn, void *memory, uint64_t size, uint64_t max)
{
	uint64_t end;
	int faults = 0;
	pthread_mutex_lock(&g_sem.lock);
	int ret = sem_refusal((uint64_t)(uintptr_t)memory, size, max);
	if (!ret && size) {
		faults = !memory || __builtin_add_overflow((uint64_t)(uintptr_t)memory, size, &end);
		if (!faults) {
			memset(memory, 0, size + (AGC_SEM_MUTATION == 1) - (AGC_SEM_MUTATION == 2));
			g_sem.base = memory;
			g_sem.labels = size / AGC_SEM_LABEL;
			g_sem.taken = 1;
		}
	} else if (!ret && AGC_SEM_MUTATION == 7) {
		g_sem.taken = 1;
	}
	pthread_mutex_unlock(&g_sem.lock);
	if (faults) {
		static unsigned noted;
		if (noted++ < 4)
			printf("[agc] %s: %#llx bytes at %p would fault; answering AGC_ERROR_SEM_NONE\n", fn,
			       (unsigned long long)size, memory);
		ret = AGC_ERROR_SEM_NONE;
	}
	printf("[agc] %s(%p, %#llx) -> %#x\n", fn, memory, (unsigned long long)size, (unsigned)ret);
	return ret;
}

int sceAgcSetAmmSemaphoreMemory(void *memory, uint64_t size)
{
	ARIEL_CALL("%p, %#llx", memory, (unsigned long long)size);
	return sem_register(__func__, memory, size, AGC_SEM_MUTATION == 4 ? AGC_SEM_MAX : UINT64_MAX);
}

int sceAgcSetSemaphoreMemory(void *memory, uint64_t size)
{
	ARIEL_CALL("%p, %#llx", memory, (unsigned long long)size);
	return sem_register(__func__, memory, size, AGC_SEM_MAX);
}

/* the label of an index: called for each job, so it takes no lock (above) */
int sceAgcGetSemaphoreLabel(uint32_t index, void **label)
{
	ARIEL_CALL_HOT("%u, %p", index, (void *)label);
	if (!g_sem.taken)
		return AGC_ERROR_SEM_NONE;
	if (index >= g_sem.labels + (AGC_SEM_MUTATION == 6))
		return AGC_ERROR_SEM_RANGE;
	if (!label) {
		static unsigned noted;
		if (noted++ < 4)
			printf("[agc] sceAgcGetSemaphoreLabel: null label pointer; answering AGC_ERROR_SEM_NONE\n");
		return AGC_ERROR_SEM_NONE;
	}
	*label = g_sem.base + (uint64_t)index * (AGC_SEM_MUTATION == 5 ? 64 : AGC_SEM_LABEL);
	return 0;
}
