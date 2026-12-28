// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/pthread_sync.c against the behaviour specified in
 * research/libkernel-spec/threads_sync_objects.md (each expectation names its section). Run by
 * `make -C system check`. Exit 0 = every expectation held and the control failed as it must.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "process.h"
#include "test_no_cancel.h"

struct ariel_process g_ariel;

/* the title's errno cell for the POSIX semaphores (the loader's TLS block in ariel-run) */
static __thread struct ariel_thread g_at;
struct ariel_thread *ariel_thread(void) { return &g_at; }

typedef void *slot;     /* the title's 8-byte handle */
int scePthreadMutexattrInit(slot *);
int scePthreadMutexattrDestroy(slot *);
int scePthreadMutexattrSettype(slot *, int);
int scePthreadMutexInit(slot *, slot *, const char *);
int scePthreadMutexDestroy(slot *);
int scePthreadMutexLock(slot *);
int scePthreadMutexTrylock(slot *);
int scePthreadMutexTimedlock(slot *, unsigned);
int scePthreadMutexUnlock(slot *);
int ariel_pthread_mutex_lock(slot *);
int ariel_pthread_mutex_unlock(slot *);
int ariel_pthread_mutex_destroy(slot *);
int scePthreadCondInit(slot *, slot *, const char *);
int scePthreadCondattrInit(slot *);
int scePthreadCondattrDestroy(slot *);
int ariel_pthread_mutex_trylock(slot *);
int scePthreadCondDestroy(slot *);
int scePthreadCondSignal(slot *);
int scePthreadCondBroadcast(slot *);
int scePthreadCondSignalto(slot *, slot);
int scePthreadCondWait(slot *, slot *);
int scePthreadCondTimedwait(slot *, slot *, unsigned);
struct ps5_timespec { int64_t tv_sec, tv_nsec; };
int ariel_pthread_cond_timedwait(slot *, slot *, const struct ps5_timespec *);
int scePthreadRwlockRdlock(slot *);
int scePthreadRwlockWrlock(slot *);
int scePthreadRwlockTryrdlock(slot *);
int scePthreadRwlockTrywrlock(slot *);
int scePthreadRwlockTimedwrlock(slot *, unsigned);
int scePthreadRwlockUnlock(slot *);
int scePthreadRwlockDestroy(slot *);
int scePthreadRwlockInit(slot *, slot *, const char *);
int scePthreadRwlockattrInit(slot *);
int scePthreadRwlockattrDestroy(slot *);
int scePthreadKeyCreate(int *, void (*)(void *));
int scePthreadKeyDelete(int);
int scePthreadSetspecific(int, const void *);
void *scePthreadGetspecific(int);
int scePthreadOnce(int32_t *, void (*)(void));
/* lot hb2 */
int scePthreadCondattrSetclock(slot *, int);
int ariel_pthread_condattr_init(slot *);
int ariel_pthread_condattr_destroy(slot *);
int ariel_pthread_condattr_setclock(slot *, int);
int ariel_pthread_cond_init(slot *, slot *);
int ariel_pthread_cond_destroy(slot *);
int ariel_sem_init(void *, int, unsigned);
int ariel_sem_destroy(void *);
int ariel_sem_wait(void *);
int ariel_sem_trywait(void *);
int ariel_sem_timedwait(void *, const struct ps5_timespec *);
int ariel_sem_post(void *);
int ariel_sem_getvalue(void *, int *);

#define S_EPERM ((int)0x80020001u)
#define S_EDEADLK ((int)0x8002000Bu)
#define S_EBUSY ((int)0x80020010u)
#define S_EINVAL ((int)0x80020016u)
#define S_ETIMEDOUT ((int)0x8002003Cu)

static int g_bad, g_checks;

static int expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got == want)
		return 1;
	if (strncmp(what, "control", 7))
		printf("[bad] %s: got %#llx, want %#llx\n", what, got, want);
	g_bad++;
	return 0;
}

static double now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

/* run fn(arg) on another thread and return its int result */
static int on_other(void *(*fn)(void *), void *arg)
{
	pthread_t t;
	void *r;
	pthread_create(&t, NULL, fn, arg);
	pthread_join(t, &r);
	return (int)(intptr_t)r;
}
static void *t_trylock(void *m) { return (void *)(intptr_t)scePthreadMutexTrylock(m); }
static void *t_trylock_posix(void *m) { return (void *)(intptr_t)ariel_pthread_mutex_trylock(m); }
static void *t_unlock(void *m) { return (void *)(intptr_t)scePthreadMutexUnlock(m); }
static void *t_trywr(void *r) { return (void *)(intptr_t)scePthreadRwlockTrywrlock(r); }
static void *t_tryrd(void *r) { return (void *)(intptr_t)scePthreadRwlockTryrdlock(r); }
int ariel_pthread_rwlock_tryrdlock(slot *);
/* a read lock taken here is given back: the thread ends, and a held one would block every writer */
static void *t_tryrd_posix(void *r)
{
	int e = ariel_pthread_rwlock_tryrdlock(r);
	if (!e && scePthreadRwlockUnlock(r))
		return (void *)(intptr_t)-1;
	return (void *)(intptr_t)e;
}

/* the same while this thread holds a read lock on another rwlock (rw_try_read's `held`: such a
 * reader passes a waiting writer, never an owning one) */
static slot g_other_rd;
static void *t_tryrd_holding(void *r)
{
	if (scePthreadRwlockRdlock(&g_other_rd))
		return (void *)(intptr_t)-2;
	void *e = t_tryrd_posix(r);
	if (scePthreadRwlockUnlock(&g_other_rd))
		return (void *)(intptr_t)-3;
	return e;
}

/* readers that wait behind one writer and then hold the lock together (title D's loader threads):
 * each takes the read lock, meets the others at the barrier while holding it, and gives it back */
static pthread_barrier_t g_rd_together;
static int g_rd_started;
static void *t_rd_wait_unlock(void *r)
{
	__atomic_add_fetch(&g_rd_started, 1, __ATOMIC_SEQ_CST);
	int e = scePthreadRwlockRdlock(r);
	pthread_barrier_wait(&g_rd_together);
	int u = scePthreadRwlockUnlock(r);
	return (void *)(intptr_t)(e ? e : u);
}

/* the unlock rule and the per-thread read count (AnyPS5 5e58891 P/src/Rwlock.cpp:48-62, 165-179) */
int ariel_pthread_rwlock_rdlock(slot *);
int ariel_pthread_rwlock_unlock(slot *);
static void *t_rw_unlock(void *r) { return (void *)(intptr_t)scePthreadRwlockUnlock(r); }
static void *t_rw_unlock_posix(void *r) { return (void *)(intptr_t)ariel_pthread_rwlock_unlock(r); }
/* a reader that takes its read lock and ends without giving it back */
static sem_t g_rd_in, g_rd_go;
static void *t_rd_hold(void *r)
{
	int e = ariel_pthread_rwlock_rdlock(r);
	sem_post(&g_rd_in);
	sem_wait(&g_rd_go);
	return (void *)(intptr_t)e;
}
static void *t_wr_wait_unlock(void *r)
{
	int e = scePthreadRwlockWrlock(r);
	int u = scePthreadRwlockUnlock(r);
	return (void *)(intptr_t)(e ? e : u);
}
/* run while a writer waits on *b: a thread with no read lock is refused, the same thread holding
 * a read on another rwlock gets in, and is refused again once both are given back. Returns a bit
 * per step that went wrong */
static slot g_rw_other;
static void *t_rd_across(void *b)
{
	int bad = 0;
	if (scePthreadRwlockTryrdlock(b) != S_EBUSY)
		bad |= 1;
	if (scePthreadRwlockRdlock(&g_rw_other))
		bad |= 2;
	if (scePthreadRwlockTryrdlock(b))
		bad |= 4;
	else if (scePthreadRwlockUnlock(b))
		bad |= 8;
	if (scePthreadRwlockUnlock(&g_rw_other))
		bad |= 16;
	if (scePthreadRwlockTryrdlock(b) != S_EBUSY)
		bad |= 32;
	return (void *)(intptr_t)bad;
}

static slot g_cm, g_cv;
static int g_flag;
static void *t_signal(void *a)
{
	/* can take the recursive mutex only if the waiter released every level */
	if (scePthreadMutexLock(&g_cm))
		return (void *)1;
	g_flag = 1;
	scePthreadCondSignal(&g_cv);
	scePthreadMutexUnlock(&g_cm);
	return NULL;
}

/* Signal wakes one waiter, Broadcast the rest (research/clean-room/title-i-libkernel.md 2.5): each
 * waiter waits once, 3 s at most; 100 ms is the time a thread wrongly woken has to show itself */
static slot g_om, g_oc;
static int g_o_in, g_o_out, g_o_bad;            /* under g_om */
static void *t_one_wait(void *a)
{
	(void)a;
	scePthreadMutexLock(&g_om);
	g_o_in++;
	int r = scePthreadCondTimedwait(&g_oc, &g_om, 3000000);
	g_o_out++;
	g_o_bad += r != 0;
	scePthreadMutexUnlock(&g_om);
	return NULL;
}
static int o_read(int *v)
{
	scePthreadMutexLock(&g_om);
	int r = *v;
	scePthreadMutexUnlock(&g_om);
	return r;
}
static void one_waiter_tests(void)
{
	pthread_t t[3];
	expect("signal with no waiter", scePthreadCondSignal(&g_oc), 0);
	for (int i = 0; i < 3; i++)
		pthread_create(&t[i], NULL, t_one_wait, NULL);
	while (o_read(&g_o_in) < 3)
		usleep(1000);
	expect("destroy with waiters: EBUSY", scePthreadCondDestroy(&g_oc), S_EBUSY);
	expect("signal with 3 waiters", scePthreadCondSignal(&g_oc), 0);
	usleep(100000);
	expect("one signal wakes exactly one of 3", o_read(&g_o_out), 1);
	expect("broadcast with 2 waiters", scePthreadCondBroadcast(&g_oc), 0);
	usleep(100000);
	expect("the broadcast wakes the other two", o_read(&g_o_out), 3);
	for (int i = 0; i < 3; i++)
		pthread_join(t[i], NULL);
	expect("no wait of the three timed out", g_o_bad, 0);
	/* scePthreadCondSignalto's EINVALs (no PS5 thread here: test_threads has the rest) */
	slot zero = NULL;
	expect("signalto null cond EINVAL", scePthreadCondSignalto(NULL, NULL), S_EINVAL);
	expect("signalto null thread EINVAL", scePthreadCondSignalto(&g_oc, NULL), S_EINVAL);
	expect("signalto null thread, zero slot EINVAL", scePthreadCondSignalto(&zero, NULL), S_EINVAL);
	expect("destroy with no waiter left", scePthreadCondDestroy(&g_oc), 0);
	expect("signalto destroyed cond EINVAL", scePthreadCondSignalto(&g_oc, (slot)(uintptr_t)0x12345), S_EINVAL);
}

/* the semaphore tests: Ariel writes only the first 8 bytes of a title's sem_t (the emulator's size,
 * rank 6; FreeBSD 11's is 16; research/clean-room/pthread.md, decision 3); 16 here, the upper 8 a
 * sentinel that must stay untouched */
struct title_sem { uint64_t word, sentinel; };
static struct title_sem g_ts;
static void *t_sem_wait(void *a) { (void)a; return (void *)(intptr_t)ariel_sem_wait(&g_ts); }
static void *t_sem_post_later(void *a)
{
	(void)a;
	usleep(30000);
	return (void *)(intptr_t)ariel_sem_post(&g_ts);
}

static struct ps5_timespec realtime_in(long ms)
{
	struct timespec t;
	clock_gettime(CLOCK_REALTIME, &t);
	t.tv_sec += ms / 1000;
	t.tv_nsec += ms % 1000 * 1000000L;
	if (t.tv_nsec >= 1000000000L)
		t.tv_sec++, t.tv_nsec -= 1000000000L;
	return (struct ps5_timespec){ t.tv_sec, t.tv_nsec };
}

static int g_once_runs;
static void once_init(void) { g_once_runs++; usleep(20000); }
static int32_t g_once;
static void *t_once(void *a) { return (void *)(intptr_t)scePthreadOnce(&g_once, once_init); }

/* The reader fast path (pthread_sync.c, "read/write locks": one compare-and-swap per read lock and
 * per read unlock, FreeBSD release/11.0.0 thr_umtx.h's urwlock). Checked under load and on the one
 * wakeup that leaves the mutex path: the last read unlock with a writer waiting */
int scePthreadRwlockTimedrdlock(slot *, unsigned);
#define ST_READERS 8
#define ST_WRITERS 2
#define ST_RUN_MS 1000
#define ST_WAIT_US 2000000u     /* a lock wait over 2 s is a lost wakeup */
static slot g_st;
static int g_st_stop, g_st_in_read, g_st_in_write;
static long g_st_plain;         /* changed only inside the write lock (relaxed atomics: no formal race) */
static long g_st_rd_bad, g_st_wr_bad, g_st_rd_err, g_st_wr_err, g_st_rd_pairs, g_st_wr_pairs;
static void *t_st_reader(void *a)
{
	(void)a;
	long pairs = 0, bad = 0, err = 0;
	for (unsigned i = 0; !__atomic_load_n(&g_st_stop, __ATOMIC_RELAXED); i++) {
		if (scePthreadRwlockTimedrdlock(&g_st, ST_WAIT_US)) { err++; continue; }
		__atomic_add_fetch(&g_st_in_read, 1, __ATOMIC_SEQ_CST);
		if (__atomic_load_n(&g_st_in_write, __ATOMIC_SEQ_CST))
			bad++;
		long p0 = __atomic_load_n(&g_st_plain, __ATOMIC_RELAXED);
		int rec = (i & 15) == 0;        /* a recursive read now and then: it passes a waiting writer */
		if (rec && scePthreadRwlockRdlock(&g_st))
			err++, rec = 0;
		if (__atomic_load_n(&g_st_plain, __ATOMIC_RELAXED) != p0)
			bad++;                  /* a writer changed it while this thread read */
		if (rec && scePthreadRwlockUnlock(&g_st))
			err++;
		__atomic_sub_fetch(&g_st_in_read, 1, __ATOMIC_SEQ_CST);
		if (scePthreadRwlockUnlock(&g_st))
			err++;
		pairs++;
	}
	__atomic_add_fetch(&g_st_rd_pairs, pairs, __ATOMIC_SEQ_CST);
	__atomic_add_fetch(&g_st_rd_bad, bad, __ATOMIC_SEQ_CST);
	__atomic_add_fetch(&g_st_rd_err, err, __ATOMIC_SEQ_CST);
	return (void *)(intptr_t)g_at.rdlock_count;
}
static void *t_st_writer(void *a)
{
	(void)a;
	long pairs = 0, bad = 0, err = 0;
	while (!__atomic_load_n(&g_st_stop, __ATOMIC_RELAXED)) {
		if (scePthreadRwlockTimedwrlock(&g_st, ST_WAIT_US)) { err++; continue; }
		if (__atomic_exchange_n(&g_st_in_write, 1, __ATOMIC_SEQ_CST))
			bad++;                  /* another writer inside */
		for (int k = 0; k < 200; k++) {
			if (__atomic_load_n(&g_st_in_read, __ATOMIC_SEQ_CST))
				bad++;          /* a reader inside */
			__atomic_add_fetch(&g_st_plain, 1, __ATOMIC_RELAXED);
		}
		__atomic_store_n(&g_st_in_write, 0, __ATOMIC_SEQ_CST);
		if (scePthreadRwlockUnlock(&g_st))
			err++;
		pairs++;
		usleep(100);            /* leave the readers time to come in */
	}
	__atomic_add_fetch(&g_st_wr_pairs, pairs, __ATOMIC_SEQ_CST);
	__atomic_add_fetch(&g_st_wr_bad, bad, __ATOMIC_SEQ_CST);
	__atomic_add_fetch(&g_st_wr_err, err, __ATOMIC_SEQ_CST);
	return NULL;
}

static double g_wk_got;
static void *t_wk_writer(void *r)
{
	int e = scePthreadRwlockTimedwrlock(r, 3000000u);
	g_wk_got = now_ms();
	if (!e)
		e = scePthreadRwlockUnlock(r);
	return (void *)(intptr_t)e;
}
/* four readers that take the lock, meet, and give it back together while a writer waits */
static pthread_barrier_t g_wk_in, g_wk_out;
static void *t_wk_reader(void *r)
{
	int e = scePthreadRwlockRdlock(r);
	pthread_barrier_wait(&g_wk_in);
	pthread_barrier_wait(&g_wk_out);
	int u = scePthreadRwlockUnlock(r);
	return (void *)(intptr_t)(e ? e : u);
}

/* the windows of pthread_sync.c's interleavings 1 and 5, held open by RW_TEST_HOOKS: the hook
 * stops one chosen thread at one point (1 after a read unlock's compare-and-swap, 2 where a writer
 * reads the word), says so on g_hk_at and goes on when g_hk_go is posted */
extern void (*rw_test_hook)(int where);
extern int rw_test_keep;
static pthread_t g_hk_thread;
static int g_hk_where;
static sem_t g_hk_at, g_hk_go;
static void hook(int where)
{
	if (where != __atomic_load_n(&g_hk_where, __ATOMIC_SEQ_CST) ||
	    !pthread_equal(pthread_self(), g_hk_thread))
		return;
	__atomic_store_n(&g_hk_where, 0, __ATOMIC_SEQ_CST);
	sem_post(&g_hk_at);
	sem_wait(&g_hk_go);
}
static void hook_on(pthread_t t, int where)
{
	g_hk_thread = t;
	__atomic_store_n(&g_hk_where, where, __ATOMIC_SEQ_CST);
}
/* a reader that takes its read, waits for g_rd_go2, gives it back */
static sem_t g_rd_in2, g_rd_go2;
static void *t_rd_hold_unlock(void *r)
{
	int e = scePthreadRwlockRdlock(r);
	sem_post(&g_rd_in2);
	sem_wait(&g_rd_go2);
	int u = scePthreadRwlockUnlock(r);
	return (void *)(intptr_t)(e ? e : u);
}
static void *t_trywr_unlock(void *r)
{
	int e = scePthreadRwlockTrywrlock(r);
	if (!e)
		e = scePthreadRwlockUnlock(r);
	return (void *)(intptr_t)e;
}
/* t_wk_writer, started only once the main thread has armed the hook for it (else it could pass
 * the hook's point before it is armed, and the test would wait for it forever) */
static sem_t g_w_start;
static void *t_wk_writer_gated(void *r)
{
	sem_wait(&g_w_start);
	return t_wk_writer(r);
}
static int g_free_done;
static void *t_destroy(void *r)
{
	int e = scePthreadRwlockDestroy(r);
	__atomic_store_n(&g_free_done, 1, __ATOMIC_SEQ_CST);
	return (void *)(intptr_t)e;
}

/* only: NULL every part, else "rw-wake", "rw-stress", "rw-order", "rw-free" or "rw-attr" alone
 * (the RW_MUTATION controls) */
static void rw_fast_tests(const char *only)
{
	sem_init(&g_hk_at, 0, 0);
	sem_init(&g_hk_go, 0, 0);
	sem_init(&g_rd_in2, 0, 0);
	sem_init(&g_rd_go2, 0, 0);
	sem_init(&g_w_start, 0, 0);
	rw_test_hook = hook;
	if (!only || !strcmp(only, "rw-order")) {
		/* interleaving 1 held open: the writer stops where it reads the word (WRITE_WAITERS set
		 * before it), the last reader gives its read back in that moment, then the writer goes
		 * on. It must get the lock: it reads count 0, or the reader saw the bit and wakes it */
		slot l = NULL;
		pthread_t rd, w;
		void *res;
		pthread_create(&rd, NULL, t_rd_hold_unlock, &l);
		sem_wait(&g_rd_in2);
		pthread_create(&w, NULL, t_wk_writer_gated, &l);
		hook_on(w, 2);
		sem_post(&g_w_start);
		sem_wait(&g_hk_at);             /* the writer is in the window */
		hook_on(rd, 1);
		sem_post(&g_rd_go2);
		sem_wait(&g_hk_at);             /* the read is given back (its compare-and-swap done) */
		double t0 = now_ms();
		sem_post(&g_hk_go);             /* the reader goes on (it may need r->lk: the writer's) */
		sem_post(&g_hk_go);             /* the writer goes on */
		pthread_join(w, &res);
		expect("rw order: the writer got the lock (not ETIMEDOUT after 3 s)", (int)(intptr_t)res, 0);
		expect("rw order: within 1 s of the read unlock", g_wk_got - t0 < 1000, 1);
		pthread_join(rd, &res);
		expect("rw order: the reader's rdlock and unlock", (int)(intptr_t)res, 0);
		expect("rw order: destroy", scePthreadRwlockDestroy(&l), 0);
	}
	if (!only || !strcmp(only, "rw-free")) {
		/* interleaving 5 held open: the last reader stops between its decrement and its wake; the
		 * writer is let in by a trywrlock's unlock instead, and the lock is destroyed. Destroy must
		 * wait for the reader's wake (it would free the object under it) and then answer 0 */
		slot l = NULL;
		pthread_t rd, w, d;
		void *res;
		rw_test_keep = 1;
		g_free_done = 0;
		pthread_create(&rd, NULL, t_rd_hold_unlock, &l);
		sem_wait(&g_rd_in2);
		pthread_create(&w, NULL, t_wk_writer, &l);
		int waiting = 0;
		for (int i = 0; i < 2000 && !waiting; i++) {
			if (on_other(t_tryrd_posix, &l) == 16)
				waiting = 1;
			else
				usleep(1000);
		}
		expect("rw free: the writer waits", waiting, 1);
		usleep(20000);
		hook_on(rd, 1);
		sem_post(&g_rd_go2);
		sem_wait(&g_hk_at);             /* count 0, the reader's wake not sent */
		expect("rw free: a trywrlock gets in and unlocks", on_other(t_trywr_unlock, &l), 0);
		pthread_join(w, &res);
		expect("rw free: the writer, woken by it, locks and unlocks", (int)(intptr_t)res, 0);
		pthread_create(&d, NULL, t_destroy, &l);
		usleep(100000);
		expect("rw free: destroy waits for the reader's wake in flight",
		       __atomic_load_n(&g_free_done, __ATOMIC_SEQ_CST), 0);
		sem_post(&g_hk_go);
		pthread_join(rd, &res);
		expect("rw free: the reader's rdlock and unlock", (int)(intptr_t)res, 0);
		pthread_join(d, &res);
		expect("rw free: destroy answers 0 after it", (int)(intptr_t)res, 0);
		expect("rw free: the slot is destroyed", (uintptr_t)l, 1);
		rw_test_keep = 0;
	}
	if (!only || !strcmp(only, "rw-wake")) {
		/* one reader leaves while a writer sleeps in its wait: the writer is woken at once */
		slot l = NULL;
		pthread_t w;
		void *res;
		expect("rw wake: rdlock", scePthreadRwlockRdlock(&l), 0);
		pthread_create(&w, NULL, t_wk_writer, &l);
		int waiting = 0;
		for (int i = 0; i < 2000 && !waiting; i++) {
			if (on_other(t_tryrd_posix, &l) == 16)
				waiting = 1;
			else
				usleep(1000);
		}
		expect("rw wake: the writer waits (a thread with no read refused)", waiting, 1);
		usleep(50000);  /* the writer is asleep in its wait */
		double t0 = now_ms();
		expect("rw wake: the last read unlock", scePthreadRwlockUnlock(&l), 0);
		pthread_join(w, &res);
		expect("rw wake: the writer got the lock (not ETIMEDOUT after 3 s)", (int)(intptr_t)res, 0);
		expect("rw wake: within 1 s of the unlock", g_wk_got - t0 < 1000, 1);
		expect("rw wake: destroy", scePthreadRwlockDestroy(&l), 0);

		/* the same with four readers leaving at once, 50 rounds: whichever is last wakes it */
		long late = 0, errs = 0;
		for (int round = 0; round < 50; round++) {
			slot m = NULL;
			pthread_t rd[4];
			pthread_barrier_init(&g_wk_in, NULL, 5);
			pthread_barrier_init(&g_wk_out, NULL, 5);
			for (int i = 0; i < 4; i++)
				pthread_create(&rd[i], NULL, t_wk_reader, &m);
			pthread_barrier_wait(&g_wk_in);
			pthread_create(&w, NULL, t_wk_writer, &m);
			while (on_other(t_tryrd_posix, &m) != 16)
				usleep(200);
			usleep(round & 1 ? 2000 : 0);
			double t1 = now_ms();
			pthread_barrier_wait(&g_wk_out);
			for (int i = 0; i < 4; i++) {
				pthread_join(rd[i], &res);
				errs += res != NULL;
			}
			pthread_join(w, &res);
			errs += res != NULL;
			late += g_wk_got - t1 >= 1000;
			errs += scePthreadRwlockDestroy(&m) != 0;
			pthread_barrier_destroy(&g_wk_in);
			pthread_barrier_destroy(&g_wk_out);
			if (late || errs)
				break;  /* one is enough (a lost wakeup costs 3 s a round) */
		}
		expect("rw wake: 4 readers leave together, 50 rounds: no error", errs, 0);
		expect("rw wake: 4 readers leave together, 50 rounds: the writer never late", late, 0);
	}
	if (!only || !strcmp(only, "rw-stress")) {
		/* directed first, so the control does not hang on timing: a reader tries while a writer
		 * owns the lock (no writer waiting), with no read held and with a read held elsewhere;
		 * both must be refused EBUSY (RW_MUTATION 1 lets both in, every time) */
		slot l = NULL;
		expect("rw stress: the directed case's wrlock", scePthreadRwlockWrlock(&l), 0);
		expect("rw stress: no reader saw a writer inside (directed: a tryrdlock while it owns the lock)",
		       on_other(t_tryrd_posix, &l), 16);
		expect("rw stress: no reader saw a writer inside (directed: the same with a read held elsewhere)",
		       on_other(t_tryrd_holding, &l), 16);
		expect("rw stress: the directed case's unlock", scePthreadRwlockUnlock(&l), 0);
		expect("rw stress: the directed case's destroy", scePthreadRwlockDestroy(&l), 0);
		expect("rw stress: the other rwlock's destroy", scePthreadRwlockDestroy(&g_other_rd), 0);
		pthread_t rd[ST_READERS], wr[ST_WRITERS];
		void *res;
		long held_left = 0;
		for (int i = 0; i < ST_READERS; i++)
			pthread_create(&rd[i], NULL, t_st_reader, NULL);
		for (int i = 0; i < ST_WRITERS; i++)
			pthread_create(&wr[i], NULL, t_st_writer, NULL);
		usleep(ST_RUN_MS * 1000);
		__atomic_store_n(&g_st_stop, 1, __ATOMIC_SEQ_CST);
		for (int i = 0; i < ST_READERS; i++) {
			pthread_join(rd[i], &res);
			held_left += (intptr_t)res;
		}
		for (int i = 0; i < ST_WRITERS; i++)
			pthread_join(wr[i], NULL);
		printf("[sync] rw stress: %ld read pairs, %ld write pairs in %d ms (%d readers, %d writers)\n",
		       g_st_rd_pairs, g_st_wr_pairs, ST_RUN_MS, ST_READERS, ST_WRITERS);
		expect("rw stress: no reader saw a writer inside", g_st_rd_bad, 0);
		expect("rw stress: no writer saw a reader or another writer inside", g_st_wr_bad, 0);
		expect("rw stress: every rdlock / unlock answered 0 (no 2 s wait)", g_st_rd_err, 0);
		expect("rw stress: every wrlock / unlock answered 0 (no 2 s wait)", g_st_wr_err, 0);
		expect("rw stress: the readers got in", g_st_rd_pairs > 0, 1);
		expect("rw stress: the writers got in", g_st_wr_pairs > 0, 1);
		expect("rw stress: no write lost", __atomic_load_n(&g_st_plain, __ATOMIC_RELAXED), g_st_wr_pairs * 200);
		expect("rw stress: each reader's count back to 0", held_left, 0);
		expect("rw stress: the lock is free at the end", scePthreadRwlockTrywrlock(&g_st), 0);
		expect("rw stress: wr unlock", scePthreadRwlockUnlock(&g_st), 0);
		expect("rw stress: destroy", scePthreadRwlockDestroy(&g_st), 0);
	}
	if (!only || !strcmp(only, "rw-attr")) {
		/* research/clean-room/title-i-rwlockattr.md, section 5 */
		const slot junk = (slot)(uintptr_t)0xDEADBEEF0ull;
		slot a = junk, b = junk, l = NULL;
		expect("rw attr: init over junk", scePthreadRwlockattrInit(&a), 0);
		expect("rw attr: init stored a new handle", a && a != junk, 1);
		/* the title's sequence: the lock outlives its attribute */
		expect("rw attr: rwlock init with it", scePthreadRwlockInit(&l, &a, "l"), 0);
		expect("rw attr: destroy", scePthreadRwlockattrDestroy(&a), 0);
		expect("rw attr: destroy clears the slot", (uintptr_t)a, 0);
		expect("rw attr: the lock's wrlock", scePthreadRwlockWrlock(&l), 0);
		expect("rw attr: the lock's unlock", scePthreadRwlockUnlock(&l), 0);
		expect("rw attr: the lock's destroy", scePthreadRwlockDestroy(&l), 0);
		expect("rw attr: destroy again (a slot of 0)", scePthreadRwlockattrDestroy(&a), S_EINVAL);
		expect("rw attr: init null", scePthreadRwlockattrInit(NULL), S_EINVAL);
		expect("rw attr: destroy null", scePthreadRwlockattrDestroy(NULL), S_EINVAL);
		/* two live: each its own; the copy of a destroyed handle is a foreign value */
		expect("rw attr: init on the destroyed slot", scePthreadRwlockattrInit(&a), 0);
		expect("rw attr: a second init", scePthreadRwlockattrInit(&b), 0);
		expect("rw attr: two handles", a && b && a != b, 1);
		slot old = a, foreign = junk;
		expect("rw attr: destroy the first", scePthreadRwlockattrDestroy(&a), 0);
		expect("rw attr: a foreign value, destroyed handle", scePthreadRwlockattrDestroy(&old), S_EINVAL);
		expect("rw attr: a foreign value, junk", scePthreadRwlockattrDestroy(&foreign), S_EINVAL);
		expect("rw attr: the junk stays in the slot", (uintptr_t)foreign, (uintptr_t)junk);
		expect("rw attr: the second is still valid", scePthreadRwlockInit(&l, &b, "l2"), 0);
		expect("rw attr: the second lock's destroy", scePthreadRwlockDestroy(&l), 0);
		expect("rw attr: destroy the second", scePthreadRwlockattrDestroy(&b), 0);
	}
	if (!only) {
		/* timing, not a check: one thread, a lock nobody else uses */
		slot t = NULL;
		scePthreadRwlockRdlock(&t);
		scePthreadRwlockUnlock(&t);
		enum { N = 2000000 };
		double t0 = now_ms();
		for (int i = 0; i < N; i++) {
			scePthreadRwlockRdlock(&t);
			scePthreadRwlockUnlock(&t);
		}
		double ns = (now_ms() - t0) * 1e6 / N;
		printf("[sync] timing (not a check): %.1f ns per uncontended scePthreadRwlockRdlock + Unlock pair, one thread\n", ns);
		scePthreadRwlockDestroy(&t);
	}
	rw_test_hook = NULL;
	sem_destroy(&g_hk_at);
	sem_destroy(&g_hk_go);
	sem_destroy(&g_rd_in2);
	sem_destroy(&g_rd_go2);
	sem_destroy(&g_w_start);
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	/* control: expect() must see a wrong value (Linux ETIMEDOUT 110 instead of FreeBSD 60) */
	int before = g_bad;
	expect("control (must fail)", (int)(0x80020000u | 110), S_ETIMEDOUT);
	int control_ok = g_bad == before + 1;
	g_bad = before;
	/* `test_sync rw-wake|rw-stress|rw-order|rw-free|rw-attr`: that part alone (the RW_MUTATION
	 * controls) */
	if (argc > 1) {
		rw_fast_tests(argv[1]);
		printf("[sync] %s: %d expectations, %d wrong\n", argv[1], g_checks - 1, g_bad);
		return g_bad || !control_ok;
	}

	/* Mutex attributes + Mutexes: default ERRORCHECK, relock EDEADLK; unlock by non-owner EPERM */
	slot a = NULL, m = NULL;
	expect("mutexattr init", scePthreadMutexattrInit(&a), 0);
	expect("settype 5 is EINVAL", scePthreadMutexattrSettype(&a, 5), S_EINVAL);
	expect("init (default attr)", scePthreadMutexInit(&m, NULL, "t"), 0);
	expect("lock", scePthreadMutexLock(&m), 0);
	expect("errorcheck relock", scePthreadMutexLock(&m), S_EDEADLK);
	expect("errorcheck trylock by owner", scePthreadMutexTrylock(&m), S_EBUSY);
	expect("trylock by another thread", on_other(t_trylock, &m), S_EBUSY);
	expect("unlock by another thread", on_other(t_unlock, &m), S_EPERM);
	expect("destroy while owned", scePthreadMutexDestroy(&m), S_EBUSY);
	expect("unlock", scePthreadMutexUnlock(&m), 0);
	expect("unlock again", scePthreadMutexUnlock(&m), S_EPERM);
	expect("destroy", scePthreadMutexDestroy(&m), 0);
	expect("destroyed sentinel", (uintptr_t)m, 2);
	expect("lock after destroy", scePthreadMutexLock(&m), S_EINVAL);

	/* recursive: counts up and down */
	slot r = NULL;
	expect("settype recursive", scePthreadMutexattrSettype(&a, 2), 0);
	expect("init recursive", scePthreadMutexInit(&r, &a, "r"), 0);
	expect("rec lock 1", scePthreadMutexLock(&r), 0);
	expect("rec lock 2", scePthreadMutexTrylock(&r), 0);
	expect("rec unlock 1", scePthreadMutexUnlock(&r), 0);
	expect("still held after one unlock", on_other(t_trylock, &r), S_EBUSY);
	expect("rec unlock 2", scePthreadMutexUnlock(&r), 0);
	expect("free after two unlocks", on_other(t_trylock, &r), 0);
	/* (the other thread exited holding it; take a fresh one) */
	expect("attr destroy", scePthreadMutexattrDestroy(&a), 0);
	expect("attr slot zeroed", (uintptr_t)a, 0);

	/* static initializers: 0 -> ERRORCHECK, 1 -> ADAPTIVE (both EDEADLK on relock) */
	slot s0 = NULL, s1 = (slot)1;
	expect("static 0 lock", scePthreadMutexLock(&s0), 0);
	expect("static 0 created", (uintptr_t)s0 > 2, 1);
	expect("static 0 relock", scePthreadMutexLock(&s0), S_EDEADLK);
	expect("static 1 lock", scePthreadMutexLock(&s1), 0);
	expect("static 1 relock (adaptive)", scePthreadMutexLock(&s1), S_EDEADLK);
	scePthreadMutexUnlock(&s1);
	/* POSIX spelling: bare FreeBSD errno; destroy of a never-used static slot zeroes it */
	expect("posix relock bare EDEADLK", ariel_pthread_mutex_lock(&s0), 11);
	expect("posix unlock", ariel_pthread_mutex_unlock(&s0), 0);
	expect("posix unlock again bare EPERM", ariel_pthread_mutex_unlock(&s0), 1);
	slot su = (slot)1;
	expect("posix destroy unused static", ariel_pthread_mutex_destroy(&su), 0);
	expect("posix destroy zeroes", (uintptr_t)su, 0);

	/* timed: self-relock sleeps the timeout -> ETIMEDOUT 60; held by another -> ETIMEDOUT */
	slot tm = NULL;
	scePthreadMutexLock(&tm);
	double t0 = now_ms();
	expect("timedlock self-relock", scePthreadMutexTimedlock(&tm, 30000), S_ETIMEDOUT);
	double dt = now_ms() - t0;
	expect("timedlock slept >= 30 ms", dt >= 29.5, 1);

	/* Condition variables: wait releases a recursive mutex at every level, restores after */
	slot ra = NULL;
	scePthreadMutexattrInit(&ra);
	scePthreadMutexattrSettype(&ra, 2);
	scePthreadMutexInit(&g_cm, &ra, "cm");
	scePthreadCondInit(&g_cv, NULL, "cv");
	scePthreadMutexLock(&g_cm);
	scePthreadMutexLock(&g_cm);
	pthread_t sig;
	pthread_create(&sig, NULL, t_signal, NULL);
	int werr = 0;
	while (!g_flag && !werr)
		werr = scePthreadCondWait(&g_cv, &g_cm);
	void *sr;
	pthread_join(sig, &sr);
	expect("cond wait", werr, 0);
	expect("signaller took the recursive mutex", (intptr_t)sr, 0);
	expect("count restored: unlock 1", scePthreadMutexUnlock(&g_cm), 0);
	expect("count restored: unlock 2", scePthreadMutexUnlock(&g_cm), 0);
	expect("wait without the mutex", scePthreadCondWait(&g_cv, &g_cm), S_EPERM);
	scePthreadMutexLock(&g_cm);
	expect("posix trylock by another: bare EBUSY 16", on_other(t_trylock_posix, &g_cm), 16);
	t0 = now_ms();
	expect("cond timedwait", scePthreadCondTimedwait(&g_cv, &g_cm, 20000), S_ETIMEDOUT);
	expect("cond timedwait >= 20 ms", now_ms() - t0 >= 19.5, 1);
	struct ps5_timespec past = { 1, 0 }, badns = { 0, 1000000000 };
	expect("posix timedwait, past deadline", ariel_pthread_cond_timedwait(&g_cv, &g_cm, &past), 60);
	expect("posix timedwait, bad tv_nsec", ariel_pthread_cond_timedwait(&g_cv, &g_cm, &badns), 22);
	scePthreadMutexUnlock(&g_cm);
	expect("cond destroy", scePthreadCondDestroy(&g_cv), 0);
	expect("cond destroyed sentinel", (uintptr_t)g_cv, 1);
	expect("signal after destroy", scePthreadCondSignal(&g_cv), S_EINVAL);

	one_waiter_tests();

	/* Condattr: an Ariel object (clock 0); a cond made with it works; one Ariel did not make is
	 * EINVAL (AnyPS5 P/src/Cond.cpp:203-218) */
	slot ca = NULL, cv2 = NULL;
	expect("condattr init", scePthreadCondattrInit(&ca), 0);
	expect("condattr handle set", ca != NULL, 1);
	expect("cond init with the condattr", scePthreadCondInit(&cv2, &ca, "cv2"), 0);
	scePthreadMutexLock(&g_cm);
	expect("cond (condattr) timedwait", scePthreadCondTimedwait(&cv2, &g_cm, 1000), S_ETIMEDOUT);
	scePthreadMutexUnlock(&g_cm);
	expect("cond (condattr) destroy", scePthreadCondDestroy(&cv2), 0);
	slot bogus = (slot)(uintptr_t)0xDEADBEEF0ull, cv3 = NULL;
	expect("cond init with a foreign condattr EINVAL", scePthreadCondInit(&cv3, &bogus, "cv3"), S_EINVAL);
	expect("condattr destroy", scePthreadCondattrDestroy(&ca), 0);
	expect("condattr destroy clears the slot", (intptr_t)ca, 0);
	expect("condattr destroy again EINVAL", scePthreadCondattrDestroy(&ca), S_EINVAL);
	expect("condattr init null EINVAL", scePthreadCondattrInit(NULL), S_EINVAL);

	/* Read/write locks: zero slot created; recursive read; writer excluded; EDEADLK; EPERM */
	slot rw = NULL;
	expect("rdlock", scePthreadRwlockRdlock(&rw), 0);
	expect("recursive rdlock", scePthreadRwlockRdlock(&rw), 0);
	expect("trywrlock by another, readers in", on_other(t_trywr, &rw), S_EBUSY);
	expect("rd unlock 1", scePthreadRwlockUnlock(&rw), 0);
	expect("rd unlock 2", scePthreadRwlockUnlock(&rw), 0);
	expect("unlock with nothing held", scePthreadRwlockUnlock(&rw), S_EPERM);
	expect("wrlock", scePthreadRwlockWrlock(&rw), 0);
	expect("wrlock again", scePthreadRwlockWrlock(&rw), S_EDEADLK);
	expect("tryrdlock by writer", scePthreadRwlockTryrdlock(&rw), S_EBUSY);
	expect("tryrdlock by another", on_other(t_tryrd, &rw), S_EBUSY);
	expect("timedwrlock by writer", scePthreadRwlockTimedwrlock(&rw, 10000), S_ETIMEDOUT);
	expect("destroy while held", scePthreadRwlockDestroy(&rw), S_EBUSY);
	expect("wr unlock", scePthreadRwlockUnlock(&rw), 0);
	expect("rwlock destroy", scePthreadRwlockDestroy(&rw), 0);
	expect("rwlock destroyed sentinel", (uintptr_t)rw, 1);

	/* pthread_rwlock_tryrdlock (title E, libScePosix): the bare errno; a zero slot is created */
	slot prw = NULL;
	expect("posix tryrdlock on a zero slot", ariel_pthread_rwlock_tryrdlock(&prw), 0);
	expect("posix tryrdlock made the object", prw != NULL && (uintptr_t)prw != 1, 1);
	expect("posix tryrdlock again (recursive read)", ariel_pthread_rwlock_tryrdlock(&prw), 0);
	expect("posix tryrdlock by another reader", on_other(t_tryrd_posix, &prw), 0);
	expect("trywrlock by another, 2 reads held", on_other(t_trywr, &prw), S_EBUSY);
	expect("posix rd unlock 1", scePthreadRwlockUnlock(&prw), 0);
	expect("posix rd unlock 2", scePthreadRwlockUnlock(&prw), 0);
	expect("both reads were counted", scePthreadRwlockUnlock(&prw), S_EPERM);
	expect("wrlock", scePthreadRwlockWrlock(&prw), 0);
	expect("posix tryrdlock by the writer: bare EBUSY", ariel_pthread_rwlock_tryrdlock(&prw), 16);
	expect("posix tryrdlock by another: bare EBUSY", on_other(t_tryrd_posix, &prw), 16);
	/* control: the sce form of the same call in the same state is not the bare errno */
	expect("control: the sce form answers 0x80020010", scePthreadRwlockTryrdlock(&prw), S_EBUSY);
	expect("control: S_EBUSY is not 16", S_EBUSY != 16, 1);
	expect("wr unlock", scePthreadRwlockUnlock(&prw), 0);
	expect("destroy", scePthreadRwlockDestroy(&prw), 0);
	expect("posix tryrdlock on a destroyed slot: EINVAL", ariel_pthread_rwlock_tryrdlock(&prw), 22);
	expect("posix tryrdlock on a null slot: EINVAL", ariel_pthread_rwlock_tryrdlock(NULL), 22);

	/* Three readers blocked behind one writer, let in together: each one's read is counted as its
	 * own, so each unlock answers 0 and the lock is free afterwards (title D: a reader's unlock was
	 * refused with EPERM and its read never given back, board run 20261122 diag3) */
	slot wrw = NULL;
	pthread_t rd[3];
	pthread_barrier_init(&g_rd_together, NULL, 4);
	expect("wrlock before the readers", scePthreadRwlockWrlock(&wrw), 0);
	for (int i = 0; i < 3; i++)
		pthread_create(&rd[i], NULL, t_rd_wait_unlock, &wrw);
	while (__atomic_load_n(&g_rd_started, __ATOMIC_SEQ_CST) < 3)
		usleep(1000);
	usleep(50000);          /* the three are inside their rdlock, waiting */
	expect("wr unlock lets the readers in", scePthreadRwlockUnlock(&wrw), 0);
	/* control: with the barrier still closed the reads are held, a writer does not get in */
	usleep(50000);
	expect("control: trywrlock while the three read", scePthreadRwlockTrywrlock(&wrw), S_EBUSY);
	pthread_barrier_wait(&g_rd_together);
	for (int i = 0; i < 3; i++) {
		void *res;
		pthread_join(rd[i], &res);
		expect("a reader let in after the writer: rdlock and unlock", (int)(intptr_t)res, 0);
	}
	expect("the lock is free after the three unlocks", scePthreadRwlockTrywrlock(&wrw), 0);
	expect("wr unlock", scePthreadRwlockUnlock(&wrw), 0);
	expect("destroy", scePthreadRwlockDestroy(&wrw), 0);
	pthread_barrier_destroy(&g_rd_together);

	/* Unlock gives back one read lock whoever took it: the lock counts its readers and does not
	 * know them (AnyPS5 5e58891 P/src/Rwlock.cpp:165-179; FreeBSD release/11.0.0
	 * thr_rwlock.c:340-349, thr_umtx.h:243-268). EPERM only with no read held or under another
	 * thread's write lock. g_at is this thread's struct ariel_thread: its rdlock_count is seen */
	slot urw = NULL;
	pthread_t holder;
	void *hres;
	sem_init(&g_rd_in, 0, 0);
	sem_init(&g_rd_go, 0, 0);
	pthread_create(&holder, NULL, t_rd_hold, &urw);
	sem_wait(&g_rd_in);
	expect("this thread holds no read", g_at.rdlock_count, 0);
	/* control: the other thread's read is held, a writer does not get in */
	expect("control: trywrlock while the other thread reads", scePthreadRwlockTrywrlock(&urw), S_EBUSY);
	expect("unlock by a thread with no read while another reads", scePthreadRwlockUnlock(&urw), 0);
	expect("  its own count stays 0", g_at.rdlock_count, 0);
	expect("  the read was given back: trywrlock", scePthreadRwlockTrywrlock(&urw), 0);
	expect("unlock by another under this thread's write lock", on_other(t_rw_unlock, &urw), S_EPERM);
	expect("control: the write lock is still held", on_other(t_tryrd, &urw), S_EBUSY);
	expect("wr unlock", scePthreadRwlockUnlock(&urw), 0);
	expect("unlock with nothing held", scePthreadRwlockUnlock(&urw), S_EPERM);
	expect("unlock with nothing held, by another", on_other(t_rw_unlock, &urw), S_EPERM);
	sem_post(&g_rd_go);
	pthread_join(holder, &hres);
	expect("the holder's rdlock", (int)(intptr_t)hres, 0);
	expect("destroy", scePthreadRwlockDestroy(&urw), 0);

	/* the posix twins (libkernel and libScePosix rows): the same rule with the bare errno */
	slot pu = NULL;
	expect("posix unlock on a zero slot: bare EPERM", ariel_pthread_rwlock_unlock(&pu), 1);
	pthread_create(&holder, NULL, t_rd_hold, &pu);
	sem_wait(&g_rd_in);
	expect("posix unlock by another thread while one reads", on_other(t_rw_unlock_posix, &pu), 0);
	expect("posix unlock with nothing held: bare EPERM", ariel_pthread_rwlock_unlock(&pu), 1);
	/* control: the sce form of the same call in the same state is not the bare errno */
	expect("control: the sce form answers 0x80020001", scePthreadRwlockUnlock(&pu), S_EPERM);
	expect("posix rdlock", ariel_pthread_rwlock_rdlock(&pu), 0);
	expect("  counted on the thread", g_at.rdlock_count, 1);
	expect("posix unlock", ariel_pthread_rwlock_unlock(&pu), 0);
	expect("  the count is back to 0", g_at.rdlock_count, 0);
	sem_post(&g_rd_go);
	pthread_join(holder, &hres);
	expect("the holder's posix rdlock", (int)(intptr_t)hres, 0);
	expect("destroy", scePthreadRwlockDestroy(&pu), 0);
	sem_destroy(&g_rd_in);
	sem_destroy(&g_rd_go);

	/* A writer waits: a thread already holding a read lock, on this rwlock or on another, still
	 * gets in; a thread holding none does not (AnyPS5 P/src/Rwlock.cpp:48-52, one count per
	 * thread; FreeBSD thr_rwlock.c:153-169) */
	slot brw = NULL;
	pthread_t wr;
	expect("rdlock before the writer", scePthreadRwlockRdlock(&brw), 0);
	pthread_create(&wr, NULL, t_wr_wait_unlock, &brw);
	int wr_waiting = 0;
	for (int i = 0; i < 2000 && !wr_waiting; i++) {
		if (on_other(t_tryrd_posix, &brw) == 16)
			wr_waiting = 1;
		else
			usleep(1000);
	}
	/* control: the writer is waiting and readers with no read held are kept behind it */
	expect("control: a thread with no read is refused behind the waiting writer", wr_waiting, 1);
	expect("recursive rdlock past the waiting writer", scePthreadRwlockRdlock(&brw), 0);
	expect("recursive tryrdlock past the waiting writer", scePthreadRwlockTryrdlock(&brw), 0);
	expect("  three reads counted on the thread", g_at.rdlock_count, 3);
	expect("a read held on another rwlock passes the waiting writer, none held does not",
	       on_other(t_rd_across, &brw), 0);
	expect("control: the writer still waits", on_other(t_tryrd_posix, &brw), 16);
	expect("rd unlock 1", scePthreadRwlockUnlock(&brw), 0);
	expect("rd unlock 2", scePthreadRwlockUnlock(&brw), 0);
	expect("rd unlock 3 lets the writer in", scePthreadRwlockUnlock(&brw), 0);
	pthread_join(wr, &hres);
	expect("the writer: wrlock and unlock", (int)(intptr_t)hres, 0);
	expect("  the count is back to 0", g_at.rdlock_count, 0);
	expect("the lock is free after the writer", scePthreadRwlockTrywrlock(&brw), 0);
	expect("wr unlock", scePthreadRwlockUnlock(&brw), 0);
	expect("destroy", scePthreadRwlockDestroy(&brw), 0);
	expect("destroy the other rwlock", scePthreadRwlockDestroy(&g_rw_other), 0);

	rw_fast_tests(NULL);

	/* Keys: numbered from 1, unknown key EINVAL, Get of an unknown key NULL */
	int k = 0;
	expect("key create", scePthreadKeyCreate(&k, NULL), 0);
	expect("key is never 0", k >= 1, 1);
	expect("setspecific", scePthreadSetspecific(k, &k), 0);
	expect("getspecific", (intptr_t)scePthreadGetspecific(k), (intptr_t)&k);
	expect("key delete", scePthreadKeyDelete(k), 0);
	expect("set on deleted key", scePthreadSetspecific(k, &k), S_EINVAL);
	expect("get on deleted key", (intptr_t)scePthreadGetspecific(k), 0);
	expect("set on key 0", scePthreadSetspecific(0, &k), S_EINVAL);

	/* Once: 4 threads, init runs once, state ends 1 */
	pthread_t ot[4];
	for (int i = 0; i < 4; i++)
		pthread_create(&ot[i], NULL, t_once, NULL);
	int oerr = 0;
	for (int i = 0; i < 4; i++) {
		pthread_join(ot[i], &sr);
		oerr |= (int)(intptr_t)sr;
	}
	expect("once results", oerr, 0);
	expect("once ran once", g_once_runs, 1);
	expect("once state done", g_once, 1);
	expect("once null init", scePthreadOnce(&g_once, NULL), S_EINVAL);

	/* lot hb2 (threads-hb2.md): condattr, POSIX names (P/Posix/Cond.cpp:66-77, P/src/Cond.cpp:
	 * 220-227) */
	slot hca = NULL, hcc = NULL;
	expect("condattr init (POSIX)", ariel_pthread_condattr_init(&hca), 0);
	expect("condattr init null: 22", ariel_pthread_condattr_init(NULL), 22);
	expect("setclock 4", ariel_pthread_condattr_setclock(&hca, 4), 0);
	expect("setclock 1", ariel_pthread_condattr_setclock(&hca, 1), 0);
	expect("setclock 2", ariel_pthread_condattr_setclock(&hca, 2), 0);
	expect("setclock 0", ariel_pthread_condattr_setclock(&hca, 0), 0);
	expect("setclock 3: 22", ariel_pthread_condattr_setclock(&hca, 3), 22);
	expect("setclock 5: 22", ariel_pthread_condattr_setclock(&hca, 5), 22);
	expect("sce setclock 3: 0x80020016", scePthreadCondattrSetclock(&hca, 3), S_EINVAL);
	expect("setclock 4 again", ariel_pthread_condattr_setclock(&hca, 4), 0);
	/* a cond made with clock 4: a deadline 50 ms ahead on CLOCK_MONOTONIC; read on the realtime
	 * clock it would be decades in the spast and end at once */
	expect("cond init with the monotonic attr", ariel_pthread_cond_init(&hcc, &hca), 0);
	{
		slot mm = NULL;
		expect("mutex for the clock check", scePthreadMutexInit(&mm, NULL, NULL), 0);
		ariel_pthread_mutex_lock(&mm);
		struct timespec mt;
		clock_gettime(CLOCK_MONOTONIC, &mt);
		long ns = mt.tv_nsec + 50000000L;
		struct ps5_timespec md = { mt.tv_sec + ns / 1000000000L, ns % 1000000000L };
		double t0 = now_ms();
		expect("timedwait on the cond's monotonic clock: ETIMEDOUT 60",
		       ariel_pthread_cond_timedwait(&hcc, &mm, &md), 60);
		double took = now_ms() - t0;
		expect("  waited about 50 ms (40..1000), not at once", took >= 40 && took < 1000, 1);
		ariel_pthread_mutex_unlock(&mm);
		scePthreadMutexDestroy(&mm);
	}
	expect("cond destroy", ariel_pthread_cond_destroy(&hcc), 0);
	expect("setclock null attr: 22", ariel_pthread_condattr_setclock(NULL, 0), 22);
	expect("condattr destroy (POSIX)", ariel_pthread_condattr_destroy(&hca), 0);
	expect("  clears the slot", (intptr_t)hca, 0);
	expect("condattr destroy again: 22", ariel_pthread_condattr_destroy(&hca), 22);
	expect("setclock destroyed: 22", ariel_pthread_condattr_setclock(&hca, 0), 22);

	/* POSIX semaphores (research/clean-room/pthread.md 3.2): 0 or -1 with the title's errno (FreeBSD).
	 * Rank-6 pins (emulator-only answers kept by decision 4): sem_init null, getvalue null out, bytes
	 * 8.. untouched, the first 8 bytes 0 after destroy */
	int sv = -1;
	g_ts = (struct title_sem){ 0, 0x5E5E5E5E5E5E5E5Eull };
	g_at.errno_bsd = 0;
	expect("sem_init null: -1", ariel_sem_init(NULL, 0, 1), -1);
	expect("  errno EINVAL 22", g_at.errno_bsd, 22);
	g_at.errno_bsd = 0;
	expect("sem_init value 0x80000000: -1", ariel_sem_init(&g_ts, 0, 0x80000000u), -1);
	expect("  errno EINVAL 22", g_at.errno_bsd, 22);
	expect("  slot untouched", (long long)g_ts.word, 0);
	g_at.errno_bsd = 0;
	expect("sem_wait before init: -1", ariel_sem_wait(&g_ts), -1);
	expect("  errno EINVAL 22", g_at.errno_bsd, 22);
	expect("sem_init 2", ariel_sem_init(&g_ts, 0, 2), 0);
	expect("  bytes 0..7 set by init (non-zero)", g_ts.word != 0, 1);
	expect("  bytes 8.. untouched", (long long)g_ts.sentinel, (long long)0x5E5E5E5E5E5E5E5Eull);
	expect("getvalue 2", (ariel_sem_getvalue(&g_ts, &sv), sv), 2);
	expect("getvalue null out: -1", ariel_sem_getvalue(&g_ts, NULL), -1);
	expect("trywait", ariel_sem_trywait(&g_ts), 0);
	expect("wait", ariel_sem_wait(&g_ts), 0);
	expect("getvalue 0", (ariel_sem_getvalue(&g_ts, &sv), sv), 0);
	g_at.errno_bsd = 0;
	expect("trywait at 0: -1", ariel_sem_trywait(&g_ts), -1);
	expect("  errno EAGAIN 35 (not Linux 11)", g_at.errno_bsd, 35);
	struct ps5_timespec soon = realtime_in(50);
	double ts0 = now_ms();
	g_at.errno_bsd = 0;
	expect("timedwait 50 ms at 0: -1", ariel_sem_timedwait(&g_ts, &soon), -1);
	double tswait = now_ms() - ts0;
	expect("  errno ETIMEDOUT 60 (not Linux 110)", g_at.errno_bsd, 60);
	expect("  waited about 50 ms (40..1000)", tswait >= 40 && tswait < 1000, 1);
	struct ps5_timespec spast = { 0, 0 };
	g_at.errno_bsd = 0;
	expect("timedwait spast deadline: -1", ariel_sem_timedwait(&g_ts, &spast), -1);
	expect("  errno ETIMEDOUT 60", g_at.errno_bsd, 60);
	struct ps5_timespec sbadns = { 0, 1000000000L };
	g_at.errno_bsd = 0;
	expect("timedwait tv_nsec 1e9 at 0: -1", ariel_sem_timedwait(&g_ts, &sbadns), -1);
	expect("  errno EINVAL 22", g_at.errno_bsd, 22);
	expect("post", ariel_sem_post(&g_ts), 0);
	expect("timedwait bad time with a count: taken first", ariel_sem_timedwait(&g_ts, &sbadns), 0);
	pthread_t sw;
	void *swr;
	pthread_create(&sw, NULL, t_sem_post_later, NULL);
	double tw0 = now_ms();
	expect("wait woken by a post from another thread", ariel_sem_wait(&g_ts), 0);
	expect("  after the post (>= 20 ms)", now_ms() - tw0 >= 20, 1);
	pthread_join(sw, &swr);
	expect("  the post's result", (int)(intptr_t)swr, 0);
	pthread_create(&sw, NULL, t_sem_post_later, NULL);
	struct ps5_timespec later = realtime_in(5000);
	expect("timedwait woken before its deadline", ariel_sem_timedwait(&g_ts, &later), 0);
	pthread_join(sw, &swr);
	pthread_t w2;
	pthread_create(&w2, NULL, t_sem_wait, NULL);
	usleep(20000);
	expect("post to a waiter", ariel_sem_post(&g_ts), 0);
	pthread_join(w2, &swr);
	expect("  the waiter got it", (int)(intptr_t)swr, 0);
	expect("  value 0 after", (ariel_sem_getvalue(&g_ts, &sv), sv), 0);
	expect("sem destroy", ariel_sem_destroy(&g_ts), 0);
	expect("  the first 8 bytes are 0", (long long)g_ts.word, 0);
	expect("  bytes 8.. untouched", (long long)g_ts.sentinel, (long long)0x5E5E5E5E5E5E5E5Eull);
	g_at.errno_bsd = 0;
	expect("destroy again: -1", ariel_sem_destroy(&g_ts), -1);
	expect("  errno EINVAL 22", g_at.errno_bsd, 22);
	expect("post after destroy: -1", ariel_sem_post(&g_ts), -1);
	expect("sem_init at the maximum", ariel_sem_init(&g_ts, 1, 0x7fffffffu), 0);
	g_at.errno_bsd = 0;
	expect("post at 0x7fffffff: -1", ariel_sem_post(&g_ts), -1);
	expect("  errno EOVERFLOW 84", g_at.errno_bsd, 84);
	expect("  value kept 0x7fffffff", (ariel_sem_getvalue(&g_ts, &sv), sv), 0x7fffffff);
	expect("sem destroy (max)", ariel_sem_destroy(&g_ts), 0);

	/* control 2: glibc's own sem_trywait reports Linux EAGAIN (11) in errno; read as the title's
	 * errno, the EAGAIN 35 check above must see it */
	sem_t gs;
	sem_init(&gs, 0, 0);
	errno = 0;
	sem_trywait(&gs);
	int glibc_errno = errno;
	sem_destroy(&gs);
	int before2 = g_bad;
	expect("control 2 (must fail): glibc's sem_trywait errno as FreeBSD EAGAIN", glibc_errno, 35);
	int control2_ok = g_bad == before2 + 1;
	g_bad = before2;
	if (!control2_ok)
		printf("[bad] control 2 did not fail (glibc errno %d)\n", glibc_errno);
	g_bad += !control2_ok;

	printf("[sync] %d expectations, %d wrong; control %s\n", g_checks - 1, g_bad,
	       control_ok ? "failed as it must" : "DID NOT FAIL");
	return g_bad || !control_ok;
}
