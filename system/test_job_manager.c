// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/job_manager.c (libSceJobManager) against
 * research/libSceJobManager-spec.md, with Ariel's own thread and semaphore code under it. Used as
 * title I uses it: its sizes and settings, the factory and the sequence through their tables.
 * Run by `make -C system check`; built again with JOBMGR_MUTATION 1..3 as its controls.
 */
#define _GNU_SOURCE
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }

struct query { uint32_t w[8]; uint64_t queues; };
struct config { uint32_t version, affinity, stack, priority; const char *name; uint32_t w[4]; };
struct object { uint64_t w[10]; };
struct seq { int (**vt)(); };
struct fac { int (**vt)(); };
#define CTOR     _ZN3sce3Job10JobManagerC1Ev
#define DTOR     _ZN3sce3Job10JobManagerD1Ev
#define NEED     _ZN3sce3Job10JobManager27calculateRequiredMemorySizeEPKNS1_21MemorySizeQueryParamsE
#define INIT     _ZN3sce3Job10JobManager10initializeEPvmjjjmPKNS1_12ConfigParamsE
#define SHUTDOWN _ZN3sce3Job10JobManager8shutdownEv
#define PERSIST  _ZN3sce3Job10JobManager24setPersistentThreadCountEj
#define FACTORY  _ZN3sce3Job10JobManager27getSequenceFactoryInterfaceENS1_8PriorityE
void CTOR(struct object *), DTOR(struct object *);
size_t NEED(const struct query *);
int INIT(struct object *, void *, size_t, uint32_t, uint32_t, uint32_t, uint64_t, const struct config *);
int SHUTDOWN(struct object *), PERSIST(struct object *, uint32_t);
struct fac *FACTORY(struct object *, uint16_t);

typedef void (*job_fn)(void *, uint32_t);
typedef int (*create_fn)(struct fac *, struct seq **, uint32_t, uint32_t, uint32_t, uint32_t, const char *);
typedef int (*release_fn)(struct fac *, struct seq *);
typedef int (*add_fn)(struct seq *, job_fn, void *, int32_t, const char *);
typedef int (*seq_fn)(struct seq *);
static int create(struct fac *f, struct seq **s, uint32_t e, uint32_t j, uint32_t b, uint32_t w)
{ return ((create_fn)f->vt[0])(f, s, e, j, b, w, "ScePfxJobWorker"); }
static int release(struct fac *f, struct seq *s) { return ((release_fn)f->vt[1])(f, s); }
static int add(struct seq *s, job_fn fn, void *arg, int32_t n) { return ((add_fn)s->vt[0])(s, fn, arg, n, "PfxTask"); }
static int barrier(struct seq *s) { return ((seq_fn)s->vt[1])(s); }
static int wait_all(struct seq *s) { return ((seq_fn)s->vt[2])(s); }

static int g_checks, g_bad;
static void expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got != want) {
		printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
		g_bad++;
	}
}
/* until *v is n, at most 5 s: the checks beside the wait's own must not lean on the wait */
static void settle(atomic_int *v, int n)
{
	for (int i = 0; i < 5000 && atomic_load(v) < n; i++)
		usleep(1000);
}

#ifndef JOBMGR_MUTATION
#define JOBMGR_MUTATION 0
#endif
/* Control 2's wait returns at once, so nothing says when the limits it gives back are there: a while, or on a loaded
 * PC the next step is over a limit, the error stays, and each settle after it takes its whole 5 s. */
static void limits_back(void)
{
#if JOBMGR_MUTATION == 2
	usleep(100000);
#endif
}
/* that control is judged before the steps, which would each need that while */
#define STEPS (JOBMGR_MUTATION == 2 ? 0 : 2000)

static pthread_t g_main;
static atomic_int g_ran, g_on_main, g_seen[0x1000], g_wrong_name, g_slow, g_slow_at_b, g_b, g_order_n;
static int g_order[8];
static atomic_bool g_gate;
static void element(void *arg, uint32_t i)
{
	if (pthread_equal(pthread_self(), g_main))
		atomic_fetch_add(&g_on_main, 1);
	const char *name = ariel_thread_name();
	if (!name || strcmp(name, "ScePhysicsEffects"))
		atomic_fetch_add(&g_wrong_name, 1);
	if (arg == g_seen && i < 0x1000)
		atomic_fetch_add(&g_seen[i], 1);
	atomic_fetch_add(&g_ran, 1);
}
static void slow(void *arg, uint32_t i) { (void)arg; (void)i; usleep(20000); atomic_fetch_add(&g_slow, 1); }
static void after_slow(void *arg, uint32_t i) { (void)arg; (void)i; atomic_store(&g_slow_at_b, atomic_load(&g_slow)); atomic_fetch_add(&g_b, 1); }
static void hold(void *arg, uint32_t i) { (void)i; atomic_fetch_add((atomic_int *)arg, 1); while (!atomic_load(&g_gate)) usleep(200); }
static void note(void *arg, uint32_t i) { (void)i; g_order[atomic_fetch_add(&g_order_n, 1)] = (int)(intptr_t)arg; }

static int in_child(void (*fn)(void))
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		alarm(10);
		fn();
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
static struct object g_o;
static void odd_priority(void) { FACTORY(&g_o, 2); }
static void compute_size(void) { NEED(&(struct query){ .w = { 1, 5, 1, 0x1000, 0x80, 0x40, 1, 1 }, .queues = 1 }); }

int main(void)
{
	if (ariel_threads_init_main())
		return 2;
	g_main = pthread_self();
	const struct query q = { .w = { 0, 5, 1, 0x1000, 0x80, 0x40, 1 } };     /* title I's */
	const struct config c = { .affinity = 0x2003e, .stack = 0x10000, .priority = 600, .name = "ScePhysicsEffects",
				  .w = { 50 } };
	/* 0x440 + 0x280 + 0x240 + 0x800, and 195 entries of 72 bytes */
	size_t need = NEED(&q);
	expect("the size for title I", (long long)need, 18392);
	struct query bad = q;
	bad.w[1] = 14;
	expect("the size for 14 workers", (long long)NEED(&bad), 0);
	bad = q;
	bad.w[4] = 0x400;
	expect("the size for too many jobs", (long long)NEED(&bad), 0);
	expect("the size with compute sequences stops", in_child(compute_size), 7);

	uint8_t *mem = aligned_alloc(256, 0x8000);
	memset(mem, 0xcd, 0x8000);
	CTOR(&g_o);
	expect("no factory before initialize", FACTORY(&g_o, 1) == NULL, 1);
	expect("shutdown before initialize", SHUTDOWN(&g_o), (int)0x81581010);
	expect("setPersistentThreadCount before initialize", PERSIST(&g_o, 0), (int)0x81581010);
	expect("no memory", INIT(&g_o, NULL, need, 5, 1, 0, 0, &c), (int)0x81581001);
	expect("memory not on 256 bytes", INIT(&g_o, mem + 16, need, 5, 1, 0, 0, &c), (int)0x81581030);
	expect("no worker", INIT(&g_o, mem, need, 0, 1, 0, 0, &c), (int)0x81581000);
	expect("memory too small", INIT(&g_o, mem, 0x900, 5, 1, 0, 0, &c), (int)0x81581002);
	struct config k = c;
	k.affinity = 0x2000e;
	expect("fewer CPUs than workers", INIT(&g_o, mem, need, 5, 1, 0, 0, &k), (int)0x81581000);
	k = c;
	k.w[0] = 51;
	expect("a spin over 50 us", INIT(&g_o, mem, need, 5, 1, 0, 0, &k), (int)0x81581000);
	expect("initialize", INIT(&g_o, mem, need, 5, 1, 0, 0, &c), 0);
	expect("initialize twice", INIT(&g_o, mem, need, 5, 1, 0, 0, &c), (int)0x81581020);
	expect("setPersistentThreadCount(0)", PERSIST(&g_o, 0), 0);
	expect("more persistent threads than workers", PERSIST(&g_o, 6), (int)0x81581000);
	expect("a priority of 2 stops", in_child(odd_priority), 7);

	struct fac *f = FACTORY(&g_o, 1);
	struct seq *s = NULL, *t = NULL;
	expect("a sequence with no limits", create(f, &s, 0, 0, 0, 0), (int)0x81580000);
	expect("a sequence with a limit too high", create(f, &s, 0x8000, 1, 1, 1), (int)0x81580000);
	expect("title I's sequence", create(f, &s, 0x1000, 0x80, 0x40, 1), 0);
	expect("a second one of one", create(f, &t, 0x1000, 0x80, 0x40, 1), (int)0x81580006);
	expect("a job with no function", add(s, NULL, NULL, 1), (int)0x81580001);
	expect("a job of no element", add(s, element, NULL, 0), (int)0x81580000);

	/* 0xf00 elements: each index once, on the workers, under their name */
	expect("a job", add(s, element, g_seen, 0xf00), 0);
	expect("a wait", wait_all(s), 0);
	settle(&g_ran, 0xf00);
	limits_back();
	int once = 0;
	for (int i = 0; i < 0xf00; i++)
		once += atomic_load(&g_seen[i]) == 1;
	expect("every element runs once", once, 0xf00);
	expect("none on the title's thread", atomic_load(&g_on_main), 0);
	expect("the workers carry the title's name", atomic_load(&g_wrong_name), 0);

	/* the title's step: jobs, a barrier, a job after it, a wait */
	add(s, slow, NULL, 4);
	add(s, slow, NULL, 4);
	expect("a barrier", barrier(s), 0);
	add(s, after_slow, NULL, 1);
	wait_all(s);
	settle(&g_b, 1);
	settle(&g_slow, 8);
	limits_back();
	expect("a barrier holds the jobs after it", atomic_load(&g_slow_at_b), 8);

	atomic_store(&g_slow, 0);
	add(s, slow, NULL, 5);
	wait_all(s);
	expect("the wait returns after the jobs", atomic_load(&g_slow), 5);
	settle(&g_slow, 5);
	limits_back();

	/* a wait gives the limits back: far more than 0x80 jobs in all */
	int rc = 0;
	atomic_store(&g_ran, 0);
	for (int i = 0; i < STEPS; i++) {
		for (int j = 0; j < 4; j++) {
			rc |= add(s, element, NULL, 3);
			rc |= barrier(s);
		}
		rc |= wait_all(s);
	}
	expect("2000 steps", rc, 0);
	settle(&g_ran, 12 * STEPS);
	expect("2000 steps' elements", atomic_load(&g_ran), 12 * STEPS);

	/* past the limit: the error stays, what was accepted still runs, the release clears it */
	atomic_store(&g_ran, 0);
	expect("0x1000 elements", add(s, element, NULL, 0x1000), 0);
	expect("one more", add(s, element, NULL, 1), (int)0x81580003);
	expect("a barrier after an error", barrier(s), (int)0x81580007);
	expect("a wait after an error", wait_all(s), (int)0x81580007);
	settle(&g_ran, 0x1000);
	expect("what was accepted ran", atomic_load(&g_ran), 0x1000);
	expect("release", release(f, s), 0);
	expect("release twice", release(f, s), (int)0x81580007);
	expect("shutdown", SHUTDOWN(&g_o), 0);

	/* two sequences, one worker held: the higher priority first, though added last */
	k = c;
	k.affinity = 0x10002;
	expect("one worker, two sequences", INIT(&g_o, mem, 0x8000, 1, 2, 0, 0, &k), 0);
	struct fac *low = FACTORY(&g_o, 0), *high = FACTORY(&g_o, 1);
	rc = create(low, &s, 16, 16, 1, 1) | create(high, &t, 16, 16, 1, 1);
	atomic_int held = 0;
	rc |= add(s, hold, &held, 1);
	settle(&held, 1);
	rc |= add(s, note, (void *)1, 1) | add(s, note, (void *)2, 1) | add(t, note, (void *)3, 1);
	atomic_store(&g_gate, true);
	settle(&g_order_n, 3);
	rc |= release(low, s) | release(high, t);
	expect("the calls", rc, 0);
	expect("priority 1 first, then in order", g_order[0] * 100 + g_order[1] * 10 + g_order[2], 312);
	expect("shutdown again", SHUTDOWN(&g_o), 0);
	DTOR(&g_o);
	int over = 0;
	for (size_t i = 0; i < 16; i++)
		over += mem[i] != 0xcd;
	expect("the head is not written", over, 0);
	free(mem);
	printf("[job-manager] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad != 0;
}
