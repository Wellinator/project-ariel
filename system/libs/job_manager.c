// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceJobManager, sce::Job::JobManager (research/libSceJobManager-spec.md). Class A.
 * Real jobs on real threads: `initialize` starts worker threads of the title's kind (scePthreadCreate,
 * with the title's priority, affinity, stack and name), a sequence takes jobs, barriers and waits in
 * order, and the title's own threads only submit and wait.
 *
 * Sources: the console's library as titles A and C ship it (read, never loaded, executed or copied),
 * for the meaning, limits, sizes, order and errors; title I's executable for how it is used. The code
 * is Ariel's own: one lock per manager where the console's queues are lock-free. All state lives in
 * the memory the title gives, within the size the console asks for it.
 *
 * Not provided, stops by name: compute sequences (GPU jobs), a priority other than 0 and 1.
 */
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "process.h"

#ifndef JOBMGR_MUTATION
#define JOBMGR_MUTATION 0       /* 1..3: one rule removed, for test_job_manager's controls */
#endif

int scePthreadAttrInit(void **attr);
int scePthreadAttrDestroy(void **attr);
int scePthreadAttrSetinheritsched(void **attr, int inherit);
int scePthreadAttrSetschedparam(void **attr, const int *prio);
int scePthreadAttrSetstacksize(void **attr, size_t size);
int scePthreadAttrSetaffinity(void **attr, uint64_t mask);
int scePthreadCreate(void **out, void **attr, void *(*entry)(void *), void *arg, const char *name);
int scePthreadJoin(void *thread, void **ret);
int sceKernelCreateSema(void **out, const char *name, uint32_t attr, int init, int max, void *opt);
int sceKernelDeleteSema(void *sema);
int sceKernelWaitSema(void *sema, int need, unsigned *timeout);
int sceKernelSignalSema(void *sema, int count);

/* the manager's errors, then a sequence's */
#define JM_PARAM     ((int)0x81581000u)
#define JM_NULL      ((int)0x81581001u)
#define JM_MEMORY    ((int)0x81581002u)         /* the memory given is too small */
#define JM_NOT_INIT  ((int)0x81581010u)
#define JM_INIT      ((int)0x81581020u)         /* initialized already */
#define JM_ALIGN     ((int)0x81581030u)         /* the memory is not on 256 bytes */
#define SEQ_PARAM    ((int)0x81580000u)
#define SEQ_NULL     ((int)0x81580001u)
#define SEQ_NODES    ((int)0x81580002u)         /* the manager's memory holds no more entries */
#define SEQ_LIMIT    ((int)0x81580003u)         /* past the sequence's own limit */
#define SEQ_NONE     ((int)0x81580006u)         /* every sequence is in use */
#define SEQ_STATE    ((int)0x81580007u)         /* an earlier error, or not a sequence in use */

#define MAX_WORKERS   13
#define MAX_SEQUENCES 32
#define SEMA_FIFO     1
#define SEMA_MAX      0x7fffffff
/* ConfigParams.affinity: the CPUs, and one of two ways to give them */
#define AFF_CPUS      0x1fffu
#define AFF_ONE_EACH  0x10000u                  /* worker n on the n-th CPU of the mask */
#define AFF_ALL       0x20000u                  /* every worker on the whole mask */

struct query {                  /* JobManager::MemorySizeQueryParams */
	uint32_t version, workers, sequences;
	uint32_t elements, jobs, barriers, waits;       /* summed over the sequences */
	uint32_t compute_sequences;
	uint64_t compute_queues;
};
struct config {                 /* JobManager::ConfigParams, 0x28 bytes */
	uint32_t version, affinity, stack, priority;
	const char *name;
	uint32_t spin_us;
	uint32_t compute_affinity, compute_priority;
	uint32_t reserved;
};
_Static_assert(sizeof(struct query) == 0x28 && sizeof(struct config) == 0x28, "the title's structures");

enum { ELEMENTS, JOBS, BARRIERS, WAITS, LIMITS };       /* what a sequence counts */
enum kind { JOB, BARRIER, WAIT };
struct manager;
struct sequence;
typedef void (*job_fn)(void *arg, uint32_t index);

struct node {
	struct node *next;
	struct sequence *seq;
	job_fn fn;
	void *arg;
	uint32_t count, taken, done;    /* elements */
	enum kind kind;
};
struct list { struct node *first, *last; };

struct sequence {
	void *const *vt;
	struct manager *m;
	uint32_t index, priority;
	uint32_t limit[LIMITS], used[LIMITS];   /* used: taken and not given back by a wait */
	uint32_t passed[LIMITS];                /* finished since the last wait: what the next gives back */
	int error;                              /* the first one, kept until the sequence is released */
	uint32_t running;                       /* jobs let go and not finished */
	bool wait_pending;                      /* a thread sleeps on `reached` */
	struct list held;                       /* entries not let go yet, the first one a barrier or a wait */
	struct list spent;                      /* finished entries, freed at the next wait */
	void *gate, *reached;                   /* one waiting thread at a time; its wake-up */
};
struct factory { void *const *vt; struct manager *m; uint32_t priority; };
struct worker { void *thread; struct manager *m; };

struct manager {
	pthread_mutex_t lk;                     /* everything below, and every sequence */
	uint32_t workers, sequences, persistent;
	uint32_t free_sequences;                /* a bit each */
	uint32_t sleeping;                      /* on `wake`, not signalled yet */
	uint32_t spin_us;
	atomic_uint ready_elements, held_elements;      /* written under lk, read by a spinning worker */
	atomic_bool stop;
	struct list ready[2];                   /* by priority, 1 first */
	struct node *free_nodes;
	void *wake;
	struct worker *worker;
	struct sequence *seq;
	struct factory *factory;
};

/* the console's layout, for the size and so for how many entries the memory holds: a head, 0x48 bytes a
 * worker, 0x280 of queues and factories, 0x240 a sequence, 72 an entry (one is the queue's own) */
#define AT_MANAGER   0x10
#define AT_WORKERS   0x2d8
#define WORKER_SIZE  0x48
#define FIXED_SIZE   0x280
#define SEQ_SIZE     0x240
#define ENTRY_SIZE   72
#define SPARE        0x800
_Static_assert(sizeof(struct manager) <= AT_WORKERS - AT_MANAGER && sizeof(struct worker) <= WORKER_SIZE &&
	       2 * sizeof(struct factory) <= FIXED_SIZE && sizeof(struct sequence) <= SEQ_SIZE &&
	       sizeof(struct node) <= ENTRY_SIZE, "Ariel's state fits the console's memory");
static size_t align64(size_t n) { return (n + 63) & ~(size_t)63; }
static size_t fixed_at(uint32_t workers) { return align64(AT_WORKERS + (size_t)workers * WORKER_SIZE); }

/* the title's object: 0x50 bytes, the manager at +0x40 as on the console */
struct object { uint8_t opaque[0x40]; struct manager *m; };

static void stop_open(const char *fn, const char *what)
{
	char why[256];
	snprintf(why, sizeof why, "%s: %s (research/libSceJobManager-spec.md)\n", fn, what);
	ariel_stop(why);
}

/* a title's exception is not delivered while the lock is held (process.h) */
static void lock(struct manager *m)
{
	ariel_defer_begin();
	pthread_mutex_lock(&m->lk);
}
static void unlock(struct manager *m)
{
	pthread_mutex_unlock(&m->lk);
	ariel_defer_end();
}

static void push(struct list *l, struct node *n)
{
	n->next = NULL;
	*(l->last ? &l->last->next : &l->first) = n;
	l->last = n;
}
static struct node *pop(struct list *l)
{
	struct node *n = l->first;
	l->first = n->next;
	if (!l->first)
		l->last = NULL;
	return n;
}
static struct node *node_new(struct sequence *s, enum kind kind)
{
	struct node *n = s->m->free_nodes;
	if (n) {
		s->m->free_nodes = n->next;
		*n = (struct node){ .seq = s, .kind = kind };
	}
	return n;
}
static void spent_free(struct sequence *s)
{
	while (s->spent.first) {
		struct node *n = pop(&s->spent);
		n->next = s->m->free_nodes;
		s->m->free_nodes = n;
	}
}

/* ---- the order of a sequence, under the lock ---- */

/* n's elements go to the workers; `mine`: how many of them the calling worker takes itself */
static void let_go(struct node *n, uint32_t mine)
{
	struct manager *m = n->seq->m;
	push(&m->ready[n->seq->priority], n);
	n->seq->running++;
	atomic_fetch_add(&m->ready_elements, n->count);
	uint32_t wake = n->count - mine;
	if (wake > m->sleeping)
		wake = m->sleeping;
	if (wake) {
		m->sleeping -= wake;
		sceKernelSignalSema(m->wake, (int)wake);
	}
}

/* everything before the wait n is finished: its entries and counts are given back */
static void wait_reached(struct sequence *s, struct node *n)
{
	spent_free(s);
	push(&s->spent, n);
	if (!s->error) {
		s->passed[WAITS] = 1;
		for (int i = 0; i < LIMITS; i++)
			s->used[i] -= s->passed[i];
	}
	memset(s->passed, 0, sizeof s->passed);
	if (s->wait_pending) {
		s->wait_pending = false;
		sceKernelSignalSema(s->reached, 1);
	}
}

/* lets go what nothing holds any more: a barrier or a wait holds until every job before it finished */
static void advance(struct sequence *s, uint32_t mine)
{
	while (s->held.first) {
		struct node *n = s->held.first;
		if (n->kind != JOB && s->running && !(JOBMGR_MUTATION == 1 && n->kind == BARRIER))
			return;
		pop(&s->held);
		if (n->kind == JOB) {
			atomic_fetch_sub(&s->m->held_elements, n->count);
			let_go(n, mine);
			mine = 0;
		} else if (n->kind == BARRIER) {
			s->passed[BARRIERS]++;
			push(&s->spent, n);
		} else {
			wait_reached(s, n);
		}
	}
}

static void append(struct sequence *s, struct node *n)
{
	if (n->kind == JOB)
		atomic_fetch_add(&s->m->held_elements, n->count);
	push(&s->held, n);
	advance(s, 0);
}

/* ---- the workers ---- */

static uint64_t now_us(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000 + (uint64_t)t.tv_nsec / 1000;
}

/* one element of the oldest job of the higher priority; false when there is none. Lock held, given up
 * for the title's function */
static bool run_one(struct manager *m)
{
	struct list *l = &m->ready[m->ready[1].first ? 1 : 0];
	struct node *n = l->first;
	if (!n)
		return false;
	uint32_t index = JOBMGR_MUTATION == 3 ? 0 : n->taken;
	atomic_fetch_sub(&m->ready_elements, 1);
	if (++n->taken == n->count)
		pop(l);
	unlock(m);
	n->fn(n->arg, index);
	lock(m);
	if (++n->done == n->count) {
		struct sequence *s = n->seq;
		s->passed[ELEMENTS] += n->count;
		s->passed[JOBS]++;
		push(&s->spent, n);
		s->running--;
		advance(s, 1);
	}
	return true;
}

/* A worker without work spins up to spin_us while jobs are held behind a barrier (they are about to be
 * let go), and always when it is one of the persistent ones; otherwise it sleeps. */
static void *worker_main(void *arg)
{
	struct manager *m = ((struct worker *)arg)->m;
	lock(m);
	uint64_t last = now_us();
	while (!atomic_load(&m->stop)) {
		if (run_one(m)) {
			last = now_us();
			continue;
		}
		bool may_sleep = m->sleeping < m->workers - m->persistent;
		if (may_sleep && !(atomic_load(&m->held_elements) && now_us() - last < m->spin_us)) {
			m->sleeping++;
			unlock(m);
			sceKernelWaitSema(m->wake, 1, NULL);
			lock(m);
			continue;
		}
		unlock(m);
		for (int i = 0; i < 64 && !atomic_load(&m->ready_elements) && !atomic_load(&m->stop); i++)
			__builtin_ia32_pause();
		lock(m);
	}
	unlock(m);
	return NULL;
}

static void workers_start(struct manager *m, const struct config *c)
{
	uint32_t cpus = c->affinity & AFF_CPUS;
	for (uint32_t i = 0; i < m->workers; i++) {
		char name[32];
		if (c->name)
			snprintf(name, sizeof name, "%s", c->name);
		else
			snprintf(name, sizeof name, "SceJobManagerWorker%u", i);
		void *attr = NULL;
		int prio = (int)c->priority;
		scePthreadAttrInit(&attr);
		scePthreadAttrSetinheritsched(&attr, 0);
		scePthreadAttrSetschedparam(&attr, &prio);
		scePthreadAttrSetstacksize(&attr, c->stack);
		scePthreadAttrSetaffinity(&attr, c->affinity & AFF_ONE_EACH ? cpus & -cpus : cpus);
		if (c->affinity & AFF_ONE_EACH)
			cpus &= cpus - 1;
		m->worker[i].m = m;
		if (scePthreadCreate(&m->worker[i].thread, &attr, worker_main, &m->worker[i], name))
			stop_open("sce::Job::JobManager::initialize", "a worker thread could not be made");
		scePthreadAttrDestroy(&attr);
	}
}

/* ---- a sequence: the object the title calls through its table ---- */

/* what every call starts with, lock held: 0, or the error the title gets. The count goes up even past
 * the limit, as on the console; the error then stays until the release */
static int take(struct sequence *s, int what)
{
	if (s->error)
		return SEQ_STATE;
	if (s->used[what]++ >= s->limit[what])
		return s->error = SEQ_LIMIT;
	return 0;
}

/* +0x00: fn(arg, 0 .. count - 1), each on a worker, in no order; arg is not copied */
static int seq_add_job(struct sequence *s, job_fn fn, void *arg, int32_t count, const char *name)
{
	ARIEL_CALL_HOT("%p, %p, %p, %d, \"%s\"", (void *)s, (void *)(uintptr_t)fn, arg, count, name ? name : "");
	if (!fn)
		return SEQ_NULL;
	if (count < 1 || count > 0x7fff)
		return SEQ_PARAM;
	lock(s->m);
	int rc = take(s, JOBS);
	if (!rc) {
		s->used[ELEMENTS] += (uint32_t)count;
		if (s->used[ELEMENTS] > s->limit[ELEMENTS])
			rc = s->error = SEQ_LIMIT;
	}
	struct node *n = rc ? NULL : node_new(s, JOB);
	if (!rc && !n)
		rc = s->error = SEQ_NODES;
	if (n) {
		n->fn = fn;
		n->arg = arg;
		n->count = (uint32_t)count;
		append(s, n);
	}
	unlock(s->m);
	return rc;
}

/* +0x08: the jobs added after it start once every job before it finished; does not block */
static int seq_add_barrier(struct sequence *s)
{
	ARIEL_CALL_HOT("%p", (void *)s);
	lock(s->m);
	int rc = take(s, BARRIERS);
	struct node *n = rc ? NULL : node_new(s, BARRIER);
	if (!rc && !n)
		rc = s->error = SEQ_NODES;
	if (n)
		append(s, n);
	unlock(s->m);
	return rc;
}

/* +0x10: the calling thread sleeps until every entry before it finished, after an error too (what was
 * accepted still runs); it runs no job itself */
static int seq_wait(struct sequence *s)
{
	ARIEL_CALL_HOT("%p", (void *)s);
	lock(s->m);
	int rc = take(s, WAITS);
	struct node *n;
	while (!(n = node_new(s, WAIT))) {      /* another sequence's wait gives some back */
		if (!s->error)
			rc = s->error = SEQ_NODES;
		unlock(s->m);
		__builtin_ia32_pause();
		lock(s->m);
	}
	unlock(s->m);
	sceKernelWaitSema(s->gate, 1, NULL);
	lock(s->m);
	append(s, n);
	bool sleep = JOBMGR_MUTATION != 2 && s->held.last == n; /* not reached at once */
	s->wait_pending = sleep;
	unlock(s->m);
	if (sleep)
		sceKernelWaitSema(s->reached, 1, NULL);
	sceKernelSignalSema(s->gate, 1);
	return rc;
}

static void seq_dtor(struct sequence *s) { (void)s; }
static void seq_delete(struct sequence *s) { (void)s; stop_open("sce::Job sequence", "deleted by the title: it is the manager's"); }
static void seq_dispatch(struct sequence *s) { (void)s; stop_open("sce::Job sequence", "a compute dispatch: GPU jobs are not provided"); }
static void seq_indirect(struct sequence *s) { (void)s; stop_open("sce::Job sequence", "an indirect compute dispatch: GPU jobs are not provided"); }

#define SLOT(f) ((void *)(uintptr_t)(f))
/* two words before the first function, 0 on the console too (no type information) */
static void *const g_seq_vt[] = { NULL, NULL, SLOT(seq_add_job), SLOT(seq_add_barrier), SLOT(seq_wait), SLOT(seq_dtor),
				  SLOT(seq_delete), SLOT(seq_dispatch), SLOT(seq_indirect) };

/* ---- the factory ---- */

/* +0x00: the first free sequence, with its limits between two waits */
static int fac_create(struct factory *f, struct sequence **out, uint32_t elements, uint32_t jobs, uint32_t barriers,
		      uint32_t waits, const char *name)
{
	ARIEL_CALL("%p, %p, %#x, %#x, %#x, %#x, \"%s\"", (void *)f, (void *)out, elements, jobs, barriers, waits,
		   name ? name : "");
	if (!out)
		return SEQ_NULL;
	if (elements > 0x7fff || jobs > 0x3ff || barriers > 0xff || waits > 0x3f ||
	    !(elements | jobs | barriers | waits))
		return SEQ_PARAM;
	struct manager *m = f->m;
	int rc = SEQ_NONE;
	lock(m);
	if (m->free_sequences) {
		struct sequence *s = &m->seq[__builtin_ctz(m->free_sequences)];
		m->free_sequences &= m->free_sequences - 1;
		s->priority = f->priority;
		const uint32_t limit[LIMITS] = { elements, jobs, barriers, waits };
		memcpy(s->limit, limit, sizeof limit);
		memset(s->used, 0, sizeof s->used);
		memset(s->passed, 0, sizeof s->passed);
		s->error = 0;
		/* each sequence keeps one entry; without one the console does not free the sequence either */
		struct node *n = node_new(s, WAIT);
		if (n) {
			push(&s->spent, n);
			*out = s;
			rc = 0;
		} else {
			rc = SEQ_NODES;
		}
	}
	unlock(m);
	return rc;
}

/* +0x08: waits for the sequence's jobs, then frees it */
static int fac_release(struct factory *f, struct sequence *s)
{
	ARIEL_CALL("%p, %p", (void *)f, (void *)s);
	struct manager *m = f->m;
	uint32_t i = 0;
	while (i < m->sequences && s != &m->seq[i])
		i++;
	if (i == m->sequences)
		return SEQ_STATE;
	lock(m);
	bool in_use = !(m->free_sequences >> i & 1);
	unlock(m);
	if (!in_use)
		return SEQ_STATE;
	seq_wait(s);
	lock(m);
	spent_free(s);
	m->free_sequences |= 1u << i;
	unlock(m);
	return 0;
}

static void fac_dtor(struct factory *f) { (void)f; }
static void fac_delete(struct factory *f) { (void)f; stop_open("sce::Job sequence factory", "deleted by the title: it is the manager's"); }
static void fac_compute(struct factory *f) { (void)f; stop_open("sce::Job sequence factory", "a compute sequence: GPU jobs are not provided"); }
static void *const g_factory_vt[] = { NULL, NULL, SLOT(fac_create), SLOT(fac_release), SLOT(fac_dtor), SLOT(fac_delete),
				      SLOT(fac_compute), SLOT(fac_compute) };

/* ---- the manager ---- */

void _ZN3sce3Job10JobManagerC1Ev(struct object *o)
{
	ARIEL_CALL("%p", (void *)o);
	o->m = NULL;
}

/* does not shut down: with no shutdown before it the console leaves the workers running too */
void _ZN3sce3Job10JobManagerD1Ev(struct object *o)
{
	ARIEL_CALL("%p", (void *)o);
	o->m = NULL;
}

/* a static function; 0 when a parameter is out of range */
size_t _ZN3sce3Job10JobManager27calculateRequiredMemorySizeEPKNS1_21MemorySizeQueryParamsE(const struct query *q)
{
	ARIEL_CALL("%p", (const void *)q);
	if (!q || q->version > 1 || q->workers < 1 || q->workers > MAX_WORKERS || q->sequences > MAX_SEQUENCES)
		return 0;
	uint32_t compute = q->version ? q->compute_sequences : 0, all = q->sequences + compute;
	if (compute > MAX_SEQUENCES || all < 1 || all > MAX_SEQUENCES)
		return 0;
	if (q->version && (q->compute_queues >> 56 || (uint32_t)__builtin_popcountll(q->compute_queues) < compute))
		return 0;
	if (q->elements > all * 0x7fff || q->jobs > all * 0x3ff || q->barriers > all * 0xff || q->waits > all * 0x3f)
		return 0;
	if (compute)
		stop_open("sce::Job::JobManager::calculateRequiredMemorySize", "compute sequences: GPU jobs are not provided");
	size_t entries = (size_t)q->jobs + q->barriers + q->waits + all + 1;
	return fixed_at(q->workers) + FIXED_SIZE + (size_t)all * SEQ_SIZE + SPARE + entries * ENTRY_SIZE;
}

/* the title's memory laid out; false when it is too small */
static bool lay_out(struct manager *m, uint8_t *mem, size_t size)
{
	size_t at = fixed_at(m->workers), seqs = at + FIXED_SIZE, nodes = seqs + (size_t)m->sequences * SEQ_SIZE;
	size_t n = size > nodes ? ((size - nodes) / ENTRY_SIZE) & 0xffff : 0;
	if (!n)
		return false;
	m->worker = (struct worker *)(void *)(mem + AT_WORKERS);
	m->factory = (struct factory *)(void *)(mem + at);
	m->seq = (struct sequence *)(void *)(mem + seqs);
	struct node *node = (struct node *)(void *)(mem + nodes);
	for (size_t i = 0; i + 1 < n; i++) {
		node[i].next = m->free_nodes;
		m->free_nodes = &node[i];
	}
	return true;
}

int _ZN3sce3Job10JobManager10initializeEPvmjjjmPKNS1_12ConfigParamsE(struct object *o, void *mem, size_t size,
	uint32_t workers, uint32_t sequences, uint32_t compute_sequences, uint64_t compute_queues, const struct config *c)
{
	ARIEL_CALL("%p, %p, %#zx, %u, %u, %u, %#llx, %p", (void *)o, mem, size, workers, sequences, compute_sequences,
		   (unsigned long long)compute_queues, (const void *)c);
	static const struct config defaults = { .affinity = AFF_ALL | AFF_CPUS, .stack = 0x10000, .priority = 700,
						.compute_affinity = AFF_CPUS, .compute_priority = 256 };
	if (o->m)
		return JM_INIT;
	if (!mem)
		return JM_NULL;
	if ((uintptr_t)mem & 0xff)
		return JM_ALIGN;
	uint64_t all = (uint64_t)sequences + compute_sequences;
	if (!size || workers < 1 || workers > MAX_WORKERS || all < 1 || all > MAX_SEQUENCES || compute_queues >> 56 ||
	    (uint32_t)__builtin_popcountll(compute_queues) < compute_sequences)
		return JM_PARAM;
	if (size < AT_MANAGER)
		return JM_MEMORY;
	if (!c)
		c = &defaults;
	if (c->version > 1)
		return JM_PARAM;
	if (compute_sequences)
		stop_open("sce::Job::JobManager::initialize", "compute sequences: GPU jobs are not provided");
	if (size < fixed_at(workers))
		return JM_MEMORY;
	struct manager *m = (struct manager *)(void *)((uint8_t *)mem + AT_MANAGER);
	memset(m, 0, sizeof *m);
	m->workers = workers;
	m->sequences = sequences;
	if (!lay_out(m, mem, size))
		return JM_MEMORY;
	uint32_t how = c->affinity & (AFF_ONE_EACH | AFF_ALL);
	if (c->reserved || c->priority < 0x100 || c->priority > 0x2ff || c->stack < 0x4000 ||
	    (c->affinity & ~(AFF_CPUS | AFF_ONE_EACH | AFF_ALL)) || (how != AFF_ONE_EACH && how != AFF_ALL) ||
	    (uint32_t)__builtin_popcount(c->affinity & AFF_CPUS) < workers || c->spin_us > 50)
		return JM_PARAM;
	pthread_mutex_init(&m->lk, NULL);
	m->spin_us = c->spin_us;
	m->free_sequences = (uint32_t)((1ull << sequences) - 1);
	int bad = sceKernelCreateSema(&m->wake, "SceJobManagerWorkerThreadSema", SEMA_FIFO, 0, SEMA_MAX, NULL);
	for (uint32_t i = 0; i < 2; i++)
		m->factory[i] = (struct factory){ .vt = &g_factory_vt[2], .m = m, .priority = i };
	for (uint32_t i = 0; i < sequences; i++) {
		char name[32];
		snprintf(name, sizeof name, "SceJobManagerSequenceSema%02u", i);
		m->seq[i] = (struct sequence){ .vt = &g_seq_vt[2], .m = m, .index = i };
		bad |= sceKernelCreateSema(&m->seq[i].gate, name, SEMA_FIFO, 1, SEMA_MAX, NULL);
		bad |= sceKernelCreateSema(&m->seq[i].reached, name, SEMA_FIFO, 0, SEMA_MAX, NULL);
	}
	if (bad)
		stop_open("sce::Job::JobManager::initialize", "a semaphore could not be made");
	workers_start(m, c);
	o->m = m;
	printf("[job_manager] %u workers (priority %u, CPUs %#x, stack %#x), %u sequences\n", workers, c->priority,
	       c->affinity & AFF_CPUS, c->stack, sequences);
	return 0;
}

/* The workers finish the element they are in and end; jobs not started are dropped, as on the console */
int _ZN3sce3Job10JobManager8shutdownEv(struct object *o)
{
	ARIEL_CALL("%p", (void *)o);
	struct manager *m = o->m;
	if (!m)
		return JM_NOT_INIT;
	lock(m);
	atomic_store(&m->stop, true);
	if (m->sleeping)
		sceKernelSignalSema(m->wake, (int)m->sleeping);
	m->sleeping = 0;
	unlock(m);
	for (uint32_t i = 0; i < m->workers; i++)
		scePthreadJoin(m->worker[i].thread, NULL);
	sceKernelDeleteSema(m->wake);
	for (uint32_t i = 0; i < m->sequences; i++) {
		sceKernelDeleteSema(m->seq[i].gate);
		sceKernelDeleteSema(m->seq[i].reached);
	}
	pthread_mutex_destroy(&m->lk);
	o->m = NULL;
	return 0;
}

/* how many workers never sleep (0 after initialize) */
int _ZN3sce3Job10JobManager24setPersistentThreadCountEj(struct object *o, uint32_t count)
{
	ARIEL_CALL("%p, %u", (void *)o, count);
	struct manager *m = o->m;
	if (!m)
		return JM_NOT_INIT;
	if (count > m->workers)
		return JM_PARAM;
	lock(m);
	m->persistent = count;
	if (m->sleeping > m->workers - count) {
		uint32_t up = m->sleeping - (m->workers - count);
		m->sleeping -= up;
		sceKernelSignalSema(m->wake, (int)up);
	}
	unlock(m);
	return 0;
}

/* NULL before initialize; the workers serve priority 1 before 0 */
void *_ZN3sce3Job10JobManager27getSequenceFactoryInterfaceENS1_8PriorityE(struct object *o, uint16_t priority)
{
	ARIEL_CALL("%p, %u", (void *)o, priority);
	if (!o->m)
		return NULL;
	if (priority > 1)
		stop_open("sce::Job::JobManager::getSequenceFactoryInterface", "a priority other than 0 and 1");
	return &o->m->factory[priority];
}
