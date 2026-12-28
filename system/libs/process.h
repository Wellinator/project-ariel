/* SPDX-License-Identifier: MIT */
/*
 * Project Ariel - the state Ariel's PS5 libraries share with the loader (one title per process).
 */
#ifndef ARIEL_LIBS_PROCESS_H
#define ARIEL_LIBS_PROCESS_H

#include <errno.h>
#include <linux/futex.h>
#include <pthread.h>
#include <signal.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>

struct ariel_device;

/* A loaded module as Ariel's libraries see it, by module id (the DTPMOD64 value: 1 = the
 * executable, n + 1 = the n-th shipped module; system/loader/ariel_run.c). */
#define ARIEL_MAX_MODULES 32
struct ariel_module {
	const char *name;
	uint8_t *base;          /* where vaddr 0 is */
	uint64_t span;
	const uint8_t *tls_image;       /* PT_TLS: filesz bytes of .tdata, the rest up to memsz zero */
	uint64_t tls_filesz, tls_memsz, tls_align;
	/* for the unwinder (kernel_unwind.c): PT_GNU_EH_FRAME (size 0 = none) and the first PT_LOAD */
	uint64_t eh_hdr_vaddr, eh_hdr_size, seg0_vaddr, seg0_size;
	/* for sceKernelGetModuleInfoFromAddr (kernel_module.c): DT_INIT / DT_FINI, the PT_LOADs */
	uint64_t init, fini;
	uint64_t seg_vaddr[8], seg_size[8];
	int seg_prot[8];         /* ELF p_flags: PF_X 1, PF_W 2, PF_R 4 */
	unsigned nseg;
};

struct ariel_frame_ring;
struct ariel_process {
	uint8_t *exe_base;      /* where the executable's vaddr 0 is */
	void *procparam;        /* the executable's PT_SCE_PROCPARAM, mapped */
	/* callbacks the title's libc.prx registers with libkernel (run at thread exit) */
	void *thread_dtors, *thread_atexit_count, *thread_atexit_report;
	unsigned calls;         /* calls into Ariel's libraries so far, counted with --profile or ARIEL_CALL_TIME=1 only (ARIEL_CALL) */
	/* memory (kernel_memory.c) */
	struct ariel_device *dev;
	bool display;           /* ariel-run --display: dev is the card node, VideoOut drives the screen */
	bool fps;               /* ariel-run --fps: with --display, the frame-rate counter on the overlay plane */
	/* ariel-run --dump-shaders DIR: every geometry / hull shader's header and code written there
	 * (agc_shader.c, a diagnostic); NULL = off */
	const char *dump_shaders;
	uint64_t direct_size, flexible_size;
	/* modules (pthread_thread.c: __tls_get_addr, the rtld atexit hooks), index = module id */
	struct ariel_module mods[ARIEL_MAX_MODULES + 1];
	/* the highest module id: read it with ariel_nmods(), written only by the loader's publish
	 * (a release store after the slot's fields, under its load lock); title threads, the fault
	 * handler and the unwinder read the table without a lock while a module loads (C3) */
	unsigned nmods;
	uint64_t title_tls_size;        /* the executable's TLS, round(memsz, align): at tp - this */
	/* files (kernel_file.c): the Linux folder mounted read only at /app0 */
	const char *app0_dir;
	/* the shared block of ARIEL_PERF_FD (frame_ring.h): its system status page, which the launcher
	 * writes (system_service.c, pad.c read it); NULL with no launcher */
	struct ariel_frame_ring *system_page;
};

extern struct ariel_process g_ariel;

/* sceKernelGetProcParam for the libSceLibcInternal stand-in alone (kernel_rtld.c): the title's
 * process parameters without the title's heap replacements and heap settings */
void *ariel_libc_internal_proc_param(void);

/* The direct-memory figures shared by kernel_memory.c (the told size) and kernel_direct.c (the
 * pool), sdk/PROPOSAL-direct-memory-pool.md S4. The RAM floor: what stays free outside GTT for the
 * title's own process and the page cache, an Ariel figure from S2 (title D's process held 307 MiB
 * Pss_Anon, run s2a, and the kernel's slab grew by 72; rounded up to 512 for the page cache;
 * checked by T6). */
#define ARIEL_RAM_FLOOR         (512ull << 20)
/* The launcher log's fixed RAM inside that floor (sdk/PROPOSAL-launcher-log.md 5A): launcher.log
 * and launcher.log.1 on the /run tmpfs (32 MiB each), ariel-logd's network ring (64 MiB) and the
 * pipe (1 MiB), at most. Only named in the [memory] lines: the floor already holds it. */
#define ARIEL_LOG_SHARE         (129ull << 20)
/* VRAM kept for the display buffers' overlays (ariel_direct_to_vram), out of both the told size and
 * the pool's VRAM part: an Ariel figure from S2, four 3840x2160 buffers of 4 bytes (31.6 MiB each);
 * title A registered three 1080p buffers (25 MiB); checked by T5 */
#define ARIEL_DISPLAY_RESERVE   (128ull << 20)
/* /proc/meminfo MemAvailable in bytes, or 0 when it cannot be read (kernel_memory.c) */
uint64_t ariel_mem_available(void);
/* The direct pool's granule: its BOs' phys_alignment (kernel_direct.c new_bo), so the told size and
 * each heap's part are multiples of it (a multiple of the PS5's 16 KiB page) and told == backed.
 * The told size is also a multiple of 512 MiB (kernel_memory.c ARIEL_DIRECT_END_ALIGN, the largest
 * power of two dividing the PS5's 13,824 MiB), so its end is aligned as the console's is. */
#define ARIEL_DIRECT_ALIGN      (64ull << 10)
/* the told direct size from the heaps' figures and MemAvailable (0: not read, no bound), rounded
 * down to 512 MiB (0 below it); pure, the
 * test hook of test_kmem and the one source of the size for kernel_memory.c and the pool;
 * *capped (may be NULL) is set when the PS5's 13,824 MiB bound it, *gtt_part (may be NULL) to the
 * GTT part of the size (the VRAM part is the rest) */
uint64_t ariel_direct_size_of(uint64_t vram_usable, uint64_t vram_used, uint64_t gtt_usable, uint64_t gtt_used,
			      uint64_t avail, bool *capped, uint64_t *gtt_part);
/* the direct pool made now if it is not (kernel_direct.c): g_ariel.direct_size becomes the size it
 * backs; 0, or -1 with a named line */
int ariel_direct_pool_init(void);

/* the module ids published so far (g_ariel.mods[1..n] filled before n is seen; slots are never
 * removed) */
static inline unsigned ariel_nmods(void) { return __atomic_load_n(&g_ariel.nmods, __ATOMIC_ACQUIRE); }

/* The loader's only TLS block (option 3A): ARIEL_TLS_BLOCK bytes ending at the thread pointer.
 * The title's executable uses its top, tp - title_tls_size; Ariel's per-thread state is the bottom
 * ARIEL_THREAD_AREA bytes. Never a __thread of Ariel's own. */
#define ARIEL_TLS_BLOCK (2u << 20)
#define ARIEL_THREAD_AREA 256
struct ps5_thread;
struct ariel_wait;
struct ariel_thread {
	int errno_bsd;          /* the title's errno, FreeBSD numbers (__error, kernel_time.c) */
	struct ps5_thread *self;        /* this thread's PS5 thread object (pthread_thread.c) */
	int defer;              /* > 0: inside a locked section of Ariel's (kernel_exception.c) */
	int pending;            /* a raised exception arrived inside one: raise it again at the end */
	uint32_t sigmask[4];    /* the title's FreeBSD signal mask (kernel_signal.c) */
	const char *dlerror;    /* the pending dlerror() message, a constant string (kernel_module.c) */
	struct ariel_fiber_run *fiber;  /* what sceFiberRun left on this thread's stack; NULL: in no fiber (fiber.c) */
	int errno_net;          /* libSceNet's errno cell, FreeBSD numbers (sceNetErrnoLoc, net.c) */
	int cancel_type;        /* pthread_setcanceltype: 0 deferred, 2 asynchronous; recorded only */
	void *altstack_sp;      /* sigaltstack: the title's alternate signal stack (kernel_signal.c); */
	size_t altstack_size;   /* kept when disabled, as FreeBSD's td_sigstk; */
	int altstack_on;        /* 0 = SS_DISABLE, a new thread's state (zero-initialized TLS) */
	int rdlock_count;       /* read locks this thread holds, over all rwlocks (pthread_sync.c) */
	struct ariel_wait *waiting;     /* this thread's innermost wait ("waits", below) */
};
struct ariel_thread *ariel_thread(void);

/* kernel_exception.c: the host signal that carries sceKernelRaiseException, and the deferral of
 * its delivery while the thread holds a lock of Ariel's. begin/end bracket a locked section
 * (nesting allowed); open/close let a wait inside one be interrupted (the thread can be stopped
 * while it blocks) and restore the depth after. Open only with no lock held and outside glibc's own
 * waits (ariel_wait_sleep): the handler may never come back (scePthreadExit).
 * ARIEL_WAIT_MUTATION (test_ksync's controls, never in a build Ariel runs): 1 nothing is deferred,
 * 2 a thread that ends inside a wait leaves its record there. */
#ifndef ARIEL_WAIT_MUTATION
#define ARIEL_WAIT_MUTATION 0
#endif
#define ARIEL_RAISE_SIGNAL SIGUSR1
static inline void ariel_defer_check(struct ariel_thread *t)
{
	if (t->defer == 0 && __atomic_exchange_n(&t->pending, 0, __ATOMIC_RELAXED))
		raise(ARIEL_RAISE_SIGNAL);
}
static inline void ariel_defer_begin(void)
{
	struct ariel_thread *t = ariel_thread();
	if (ARIEL_WAIT_MUTATION == 1)
		return;
	__atomic_store_n(&t->defer, t->defer + 1, __ATOMIC_RELAXED);
	__atomic_signal_fence(__ATOMIC_SEQ_CST);
}
static inline void ariel_defer_end(void)
{
	struct ariel_thread *t = ariel_thread();
	if (ARIEL_WAIT_MUTATION == 1)
		return;
	__atomic_signal_fence(__ATOMIC_SEQ_CST);
	__atomic_store_n(&t->defer, t->defer - 1, __ATOMIC_RELAXED);
	ariel_defer_check(t);
}
static inline int ariel_defer_open(void)
{
	struct ariel_thread *t = ariel_thread();
	int depth = t->defer;
	__atomic_signal_fence(__ATOMIC_SEQ_CST);
	__atomic_store_n(&t->defer, 0, __ATOMIC_RELAXED);
	ariel_defer_check(t);
	return depth;
}
static inline void ariel_defer_close(int depth)
{
	struct ariel_thread *t = ariel_thread();
	__atomic_store_n(&t->defer, depth, __ATOMIC_RELAXED);
	__atomic_signal_fence(__ATOMIC_SEQ_CST);
}

/* Waits: the one way a title's thread sleeps on an object of Ariel's (condition variables, read/write
 * locks, barriers, sem_t, scePthreadJoin, the POSIX sleeps, event flags, semaphores, event queues,
 * waits on an address). The thread puts a record on its own stack, queues it in the object under the
 * object's lock, and sleeps on the record's futex word with that lock released. A title's exception
 * handler can interrupt the sleep and never return (scePthreadExit): the raise is deferred everywhere
 * else in the call, so at that moment the thread holds no lock of Ariel's and is in no glibc wait
 * (whose condition variable would keep counting it), and all it leaves behind is its records. They
 * are chained in ariel_thread()->waiting, innermost first (a handler that waits nests its own), and the
 * exit work (pthread_thread.c) calls each one's abandon, which takes the object's lock and undoes the
 * wait. A waker reaches a record only through the object's queue and under its lock, and wakes it as
 * its last access, so it never touches one whose thread has gone.
 * While the handler runs the thread is not asleep, and it may stay there for long (a stop-the-world), so
 * a wake that only one waiter gets must not end with it: FreeBSD takes a thread off the sleep queue
 * before its handler runs. A wait whose wakers choose one waiter sets `interrupted` after
 * ariel_wait_enter; kernel_exception.c calls it on the innermost wait just before the title's handler,
 * and the wait marks its record away until its sleep returns. A condition variable sets none: its wakeup
 * is settled when it is given (research/clean-room/title-i-libkernel.md, section 2). */
struct ariel_wait {
	uint32_t word;                  /* the futex: 1 = look again */
	bool queued;
	struct ariel_wait *prev, *next; /* in the object's queue, under its lock */
	void *obj;                      /* the object, for abandon */
	void (*abandon)(struct ariel_wait *w);  /* on the ending thread, deferred, no lock held */
	void (*interrupted)(struct ariel_wait *w);      /* a title's handler is about to run; the same; may be NULL */
	struct ariel_wait *outer;       /* the wait of this thread that a title's handler interrupted */
	struct ariel_wait *cancel_outer;        /* the same for the cancel registration (pthread_thread.c) */
};
struct ariel_waitq { struct ariel_wait *first, *last; };

static inline long ariel_futex_wait(uint32_t *word, uint32_t val, clockid_t clock, const struct timespec *dl)
{
	int op = FUTEX_WAIT_BITSET_PRIVATE | (clock == CLOCK_REALTIME ? FUTEX_CLOCK_REALTIME : 0);
	return syscall(SYS_futex, word, op, val, dl, NULL, FUTEX_BITSET_MATCH_ANY) ? errno : 0;
}
static inline void ariel_futex_wake(uint32_t *word, int n)
{
	syscall(SYS_futex, word, FUTEX_WAKE_PRIVATE, n, NULL, NULL, 0);
}
/* the calling thread's wait begins / ends; the raise deferred */
static inline void ariel_wait_enter(struct ariel_wait *w, void *obj, void (*abandon)(struct ariel_wait *))
{
	struct ariel_thread *t = ariel_thread();
	*w = (struct ariel_wait){ .obj = obj, .abandon = abandon, .outer = t->waiting };
	__atomic_signal_fence(__ATOMIC_SEQ_CST);
	__atomic_store_n(&t->waiting, w, __ATOMIC_RELAXED);
}
static inline void ariel_wait_leave(struct ariel_wait *w)
{
	__atomic_store_n(&ariel_thread()->waiting, w->outer, __ATOMIC_RELAXED);
	__atomic_signal_fence(__ATOMIC_SEQ_CST);
}
/* the queue, under the object's lock: w before `at` (NULL: last); remove does nothing when w is out */
static inline void ariel_waitq_add(struct ariel_waitq *q, struct ariel_wait *w, struct ariel_wait *at)
{
	w->next = at;
	w->prev = at ? at->prev : q->last;
	*(w->prev ? &w->prev->next : &q->first) = w;
	*(at ? &at->prev : &q->last) = w;
	w->queued = true;
}
static inline void ariel_waitq_remove(struct ariel_waitq *q, struct ariel_wait *w)
{
	if (!w->queued)
		return;
	*(w->prev ? &w->prev->next : &q->first) = w->next;
	*(w->next ? &w->next->prev : &q->last) = w->prev;
	w->queued = false;
}
/* under the object's lock: w's thread looks again */
static inline void ariel_wait_wake(struct ariel_wait *w)
{
	__atomic_store_n(&w->word, 1, __ATOMIC_RELEASE);
	ariel_futex_wake(&w->word, 1);
}
static inline void ariel_waitq_wake_all(struct ariel_waitq *q)
{
	for (struct ariel_wait *w = q->first; w; w = w->next)
		ariel_wait_wake(w);
}
/* sleeps until woken or the absolute time dl on `clock` (NULL: none): 0 = look again, or ETIMEDOUT.
 * lk (may be NULL) is held on entry and on return, and the raise deferred, both given up only for the
 * sleep. A wake sent before the sleep is kept in the word. The word is cleared with lk held, so the
 * caller must look at everything a waker may have changed (a registered wait's cancel included:
 * ariel_cancel_wait_begin again) before it sleeps again. */
static inline int ariel_wait_sleep(struct ariel_wait *w, pthread_mutex_t *lk, clockid_t clock,
				   const struct timespec *dl)
{
	if (lk)
		pthread_mutex_unlock(lk);
	int depth = ariel_defer_open();
	long e = ariel_futex_wait(&w->word, 0, clock, dl);
	ariel_defer_close(depth);
	if (lk)
		pthread_mutex_lock(lk);
	__atomic_store_n(&w->word, 0, __ATOMIC_SEQ_CST);
	return e == ETIMEDOUT ? ETIMEDOUT : 0;
}

/* pthread_thread.c: the title's executable TLS of the calling thread, .tdata copied and the rest
 * zeroed at tp - title_tls_size; the main thread's PS5 object (before any title code runs) */
void ariel_title_tls_init(void);
int ariel_threads_init_main(void);
/* pthread_thread.c: the calling thread's PS5 name (the title's main thread is "main"), or NULL on
 * a thread the title did not create (Ariel's own workers); read by the fault report (trap.c) */
const char *ariel_thread_name(void);
/* kernel_exception.c: the title's handler for a FreeBSD signal (1, 4, 8, 10, 11, 30), or NULL;
 * the fault report names one it does not deliver (trap.c) */
void *ariel_exception_handler(int bsd_signum);

/* The fault handler's own stack (trap.c installs it with SA_ONSTACK, C4): a thread whose stack
 * overflowed still gets its report; on its own stack the handler faults again and the kernel
 * kills the process with no line. One per title thread (pthread_thread.c), set on the thread
 * itself (sigaltstack is per thread, man 2 sigaltstack); NULL when it could not be set. */
#include <sys/mman.h>
#define ARIEL_ALTSTACK_BYTES (64u << 10)
static inline void *ariel_altstack_on(void)
{
	void *p = mmap(NULL, ARIEL_ALTSTACK_BYTES, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS,
		       -1, 0);
	if (p == MAP_FAILED)
		return NULL;
	stack_t ss = { .ss_sp = p, .ss_flags = 0, .ss_size = ARIEL_ALTSTACK_BYTES };
	if (sigaltstack(&ss, NULL)) {
		munmap(p, ARIEL_ALTSTACK_BYTES);
		return NULL;
	}
	return p;
}
static inline void ariel_altstack_off(void *p)
{
	if (!p)
		return;
	stack_t ss = { .ss_sp = NULL, .ss_flags = SS_DISABLE, .ss_size = 0 };
	sigaltstack(&ss, NULL);
	munmap(p, ARIEL_ALTSTACK_BYTES);
}
/* pthread_thread.c: the Linux CPU clock of the running thread with this PS5 thread id; 0, or -1
 * when no running thread has it (clock_gettime's CPU-clock ids, kernel_time.c) */
#include <time.h>
int ariel_thread_cpu_clock(int tid, clockid_t *out);
/* pthread_sync.c: run the calling thread's key destructors (up to 4 passes), at thread exit */
void ariel_keys_run_destructors(void);
/* pthread_thread.c: thread cancellation (research/clean-room/pthread.md, section 5). A cancellation
 * point registers the wait it is about to sleep in (begin, with the wait's own lock held; true = a
 * cancel is already pending, nothing registered; called again after a wakeup it re-checks, keeping
 * the registration on false), sleeps, ends it (end; true = act on the cancel). Both with the raise
 * deferred.
 * check acts on a pending cancel, exit acts unconditionally (scePthreadExit with PTHREAD_CANCELED,
 * logged with the point's name). sleep: the POSIX sleeps (a cancel wakes one of any length). On a
 * thread Ariel did not start every call is a no-op. */
bool ariel_cancel_wait_begin(struct ariel_wait *w);
bool ariel_cancel_wait_end(struct ariel_wait *w);
void ariel_cancel_check(const char *point);
__attribute__((noreturn)) void ariel_cancel_exit(const char *point);
void ariel_cancel_sleep(uint64_t ns, const char *point);
/* pthread_thread.c: t is a thread of this run that has neither finished nor been joined
 * (scePthreadCondSignalto, pthread_sync.c). Takes the registry's lock, then the thread's, the raise
 * deferred: call it with no lock of a synchronisation object held */
bool ariel_thread_is_live(struct ps5_thread *t);
/* kernel_equeue.c: Ariel's own event producers (VideoOut flips, GPU events) on a title's queue.
 * add: adds or updates (ident, filter) with EV_ADD | flags; trigger: marks it triggered with fflags
 * and data (and udata when set_udata), waking the waiters; remove: deletes it. 0 or the SCE code
 * (EBADF bad queue, ENOENT no such event). */
struct ariel_kevent {           /* the title's KernelEvent (research/libkernel-spec/sync.md) */
	uintptr_t ident;
	int16_t filter;
	uint16_t flags;
	uint32_t fflags;
	intptr_t data;
	void *udata;
};
#define ARIEL_EQ_RESET_ON_REPORT 1u     /* after a wait reports it: untriggered, fflags and data 0 */
int ariel_equeue_add(uint64_t eq, uintptr_t ident, int16_t filter, uint16_t flags, void *udata);
int ariel_equeue_add_opts(uint64_t eq, uintptr_t ident, int16_t filter, uint16_t flags, void *udata,
			  unsigned opts);
int ariel_equeue_trigger(uint64_t eq, uintptr_t ident, int16_t filter, uint32_t fflags, intptr_t data,
			 bool set_udata, void *udata);
/* trigger through fn, under the queue's lock: fn edits the record, told whether it was still
 * triggered (not yet reported); the event is then triggered */
int ariel_equeue_trigger_fn(uint64_t eq, uintptr_t ident, int16_t filter,
			    void (*fn)(struct ariel_kevent *ev, bool pending, void *arg), void *arg);
int ariel_equeue_remove(uint64_t eq, uintptr_t ident, int16_t filter);
bool ariel_equeue_valid(uint64_t eq);
/* a title descriptor was closed (or replaced by a dup2): its read and write events leave every
 * queue (FreeBSD kern_event.c knote_fdclose; research/clean-room/kernel_equeue_aio.md, section 5) */
void ariel_equeue_descriptor_closed(int fd);
/* the title shut a socket for reading (SHUT_RD / SHUT_RDWR): its read event answers data 0, EV_EOF
 * (FreeBSD soshutdown / sorflush; research/clean-room/kernel_equeue_aio.md, 3.1 and section 5) */
void ariel_equeue_receive_shut(int fd);
/* agc_submit.c: waits up to timeout_ns for the GPU buffers a title queued to be carried out; the
 * number left (the loader's import trap and the run's end call it; a stop calls
 * ariel_agc_submit_settle_stop, the worker may be its caller). Both end early when only held buffers
 * that no GPU work left can release remain, named in a [settle] line; it closes the queue: a later
 * submission waits until the exit. Then fix B (research/teardown-freeze.md): a job of the title
 * still unsignaled on a ring keeps the process (its VM) until the kernel times it out, at most 12 s,
 * 24 s for two hung jobs on one ring (its [settle] line printed) */
unsigned ariel_agc_submit_settle(uint64_t timeout_ns);
/* agc_submit.c, for every stop and the title's own exits (fix A, research/teardown-freeze.md): marks
 * the process ending (gates opened before each buffer), closes the queues and waits up to timeout_ns
 * for the buffers already handed over (a held wait still gets its write-backs and is handed over);
 * a submission worker that stops skips its own queue's buffers and waits, for the rest of the bound,
 * for its own last submission's fence; the queues' lock only by trylock (the fault handler may call
 * it); no TLS (the caller found by gettid); one log line in line; then fix B: a job of the title
 * still unsignaled on a ring (the worker's own last one included) keeps the process, and so its VM,
 * until the kernel has timed it out (at most 10 s + 2 s more, re-armed once after a reset while
 * another fence stays open), a second [settle] line saying so;
 * the buffers left */
unsigned ariel_agc_submit_settle_stop(uint64_t timeout_ns, char *line, size_t n);
/* agc_submit.c: whether [va, va + len) holds an address the title's queued GPU work still names
 * (sdk/PROPOSAL-vm-unmap-sync/proposal.md Amendment 1, B1): 0 none, 1 the tessellation factor ring
 * while a graphics buffer is queued, 2 the label of a wait carried on the CPU still to be read; *at
 * the first such address in the range. Takes the queues' lock briefly; kernel_direct.c calls it with
 * its memory lock held (the order: memory lock, then the queues' lock) */
int ariel_agc_submit_names(uint64_t va, uint64_t len, uint64_t *at);
/* kernel_direct.c: releases the quarantined pages of removed flexible mappings whose buffers have all
 * finished; the submission worker calls it after each buffer; returns at once when the memory lock
 * is busy or nothing is quarantined */
void ariel_direct_quarantine_drain(void);
/* kernel_direct.c, for the run's summary: the last aggregate line of the direct-memory calls (the
 * memory log's rule) and their time by phase, average microseconds per call */
void ariel_direct_report(void);
/* kernel_direct.c, for trap.c's fault and stop exits: the memory log's lines kept by the calling
 * thread under the memory lock written now (async-signal safe; nothing if it does not hold it) */
void ariel_direct_log_flush_signal(void);
/* agc_submit.c: every title queue's state, the buffers a worker holds at a wait on memory carried
 * on the CPU and the waits left on the GPU (sdk/PROPOSAL-compute-queue/amendment-2.md, W-A, W4-a), for
 * the run's summary and any stop; takes the queues' lock only if it is free within 10 ms */
void ariel_agc_submit_report_queues(void);
/* agc_submit.c: at a stop, every pending buffer of every queue, its waits and the locations it
 * writes with their values (what each would signal), the queues' lock as above */
void ariel_agc_submit_report_pending(void);
/* opens every gate of the graphics buffer on the GPU (agc_submit.c), for any stop: lock-free */
void ariel_agc_submit_open_gates(void);
/* the process is ending (ariel-run's SIGTERM / SIGINT / SIGHUP handler): opens the gates of the
 * buffer on the GPU and, from then on, every later buffer's before its submission, with no hold for
 * the display; async-signal-safe (atomics and the gate stores only) */
void ariel_agc_submit_exiting(void);
/* stop the run naming why, with the trap exit code (system/loader/trap.c) */
void ariel_stop(const char *why);
/* kernel_time.c: the process start on CLOCK_MONOTONIC, microseconds (sceKernelGetProcessTime 0) */
uint64_t ariel_process_start_us(void);
/* the initial user's id: what libSceUserService will answer and what libScePad maps to pad
 * port 0 (research/libScePad-spec.md, "User ids and ports"; AnyPS5 6c1efc7
 * core/libs/prx/libSceUserService/UserService.hpp:22) */
#define ARIEL_INITIAL_USER 0x10000000
/* kernel_file.c: sce_sys/param.json members; the writable mounts' Linux folders; /temp0 */
int ariel_param_string(const char *key, char *out, size_t outsz);
const char *ariel_mount_host(const char *name);
const char *ariel_title_id(void);
/* the system root holding the console's tree, and a console path inside it
 * (sdk/PROPOSAL-storage-layout.md) */
const char *ariel_root(void);
int ariel_root_path(char *out, size_t n, const char *console_path);
/* the root's rule as a pure function (test_files): 1 when run with sudo (the owner filled in) */
int ariel_root_resolve(const char *root_env, const char *home, const char *sudo_uid,
		       const char *sudo_gid, uid_t euid, char *out, size_t n, uid_t *own_uid, gid_t *own_gid);
/* under sudo, give a descriptor Ariel created in the tree to the owner (no-op otherwise) */
void ariel_root_own_fd(int fd);
int ariel_mkdir_p(const char *path);
int ariel_temp0_mount(bool format);
int ariel_temp0_format(void);
void ariel_temp0_umount(void);
/* /savedata<N>, N < ARIEL_SAVE_MOUNTS (libSceSaveData's mount points; AnyPS5 SaveData.hpp:43
 * SAVE_DATA_MOUNT_SLOTS 16) */
#define ARIEL_SAVE_MOUNTS 16
int ariel_save_mount(unsigned slot, const char *host);
void ariel_save_umount(unsigned slot);
/* nid.c: the NID of a symbol name (11 characters + NUL) */
#define ARIEL_NID_BYTES 12
void ariel_nid(const char *name, char out[ARIEL_NID_BYTES]);
/* libc_internal.c: libSceLibcInternal's __stdinp / __stdoutp / __stderrp, aimed by the loader at the
 * FILE objects of the libc.prx instance that serves the library */
void ariel_libc_internal_streams(void *in, void *out, void *err);
void ariel_libc_internal_fgetc(void *fn);
/* libc_stdio.c: a stub libc.prx's standard streams (Ariel's FILE objects), aimed at by
 * __stdinp / __stdoutp / __stderrp, and __srget through Ariel's fgetc */
void ariel_libc_stdio_init(void);

/* Where the run's time goes, by function (call_time.c prints it in the [run] summary): with the
 * timing on (g_ariel_call_timing: ariel-run --profile or ARIEL_CALL_TIME=1), each ARIEL_CALL also
 * counts its function's calls and the wall-clock time from the macro to the function's return (TSC
 * ticks; waits, nested Ariel calls and every thread included). A call that never returns (a stop,
 * an exit, a wait still blocked at the summary) adds no time. Off, the default, a call writes
 * nothing shared once its function's first calls are logged: the count, the time and the calls'
 * total are atomics on lines every thread writes, and with a title's threads in the same hot
 * function that cost 400-490 ns a call against 2.3 with 8 threads on the board (2026-12-05; title
 * E calls Ariel about 10 million times a second). The PS5's functions carry no such count. The
 * macro declares a variable, so it stands at the top level of the function body, once per
 * function. */
struct ariel_call_stat {
	const char *name;
	uint64_t n, ticks, max;
	uint64_t iv_n, iv_ticks;     /* n and ticks at the last ariel_call_time_interval (its thread only) */
	uint64_t main_n, main_ticks; /* the main thread's own calls and time (ariel-run --profile; it alone writes) */
	uint64_t main_iv_n, main_iv_ticks;   /* at the last ariel_call_time_interval_main (its thread only) */
	struct ariel_call_stat *next;
	int linked;
};
/* every stat a call has reached, newest first (weak: each test binary links its libraries alone) */
__attribute__((weak)) struct ariel_call_stat *g_ariel_call_stats;
/* the timing above on (1) or off (0, the default); set before the title runs, read by every call */
__attribute__((weak)) int g_ariel_call_timing;
static inline int ariel_call_timed(void)
{
#if ARIEL_CALL_TIME_MUTATION == 1       /* control (make check): every call counted and timed, as before */
	return 1;
#else
	return __atomic_load_n(&g_ariel_call_timing, __ATOMIC_RELAXED);
#endif
}
/* ariel-run --profile: the title's main thread, by its thread pointer (NULL, the default: nothing is
 * counted apart), and the innermost Ariel function that thread is inside now (NULL: none), written
 * by that thread alone and read by ariel-run's watch thread. A thread pointer is not an Ariel
 * __thread variable (process.h, ARIEL_TLS_BLOCK): the check costs one load when the profile is off. */
__attribute__((weak)) void *g_ariel_call_main_tp;
__attribute__((weak)) struct ariel_call_stat *g_ariel_call_main_cur;
struct ariel_call_timer { struct ariel_call_stat *s; uint64_t t0; struct ariel_call_stat *prev; int main, timed; };

/* on the main thread under --profile: its own count, and the call made the innermost (the previous
 * one is restored at the return, so nested calls unwind in order) */
static inline void ariel_call_main_begin(struct ariel_call_timer *t)
{
	void *tp = __atomic_load_n(&g_ariel_call_main_tp, __ATOMIC_RELAXED);
	if (!tp || tp != __builtin_thread_pointer())
		return;
	t->main = 1;
	t->prev = __atomic_load_n(&g_ariel_call_main_cur, __ATOMIC_RELAXED);
	__atomic_store_n(&t->s->main_n, __atomic_load_n(&t->s->main_n, __ATOMIC_RELAXED) + 1, __ATOMIC_RELAXED);
	__atomic_store_n(&g_ariel_call_main_cur, t->s, __ATOMIC_RELAXED);
}

/* the call's stat linked (its first call), then its number among the function's calls: with the
 * timing off, counted only while it is at most cap (the logged ones and the line after them), so
 * the shared count is read and no longer written once they are past */
static inline uint64_t ariel_call_begin(struct ariel_call_stat *s, const char *name, uint64_t cap, int timed)
{
	if (!__atomic_load_n(&s->linked, __ATOMIC_ACQUIRE) && !__atomic_exchange_n(&s->linked, 1, __ATOMIC_ACQ_REL)) {
		s->name = name;
		s->next = __atomic_load_n(&g_ariel_call_stats, __ATOMIC_RELAXED);
		while (!__atomic_compare_exchange_n(&g_ariel_call_stats, &s->next, s, true, __ATOMIC_RELEASE,
						    __ATOMIC_RELAXED))
			;
	}
	if (timed) {
		g_ariel.calls++;
		return __atomic_fetch_add(&s->n, 1, __ATOMIC_RELAXED);
	}
	uint64_t n = __atomic_load_n(&s->n, __ATOMIC_RELAXED);
	return n > cap ? n : __atomic_fetch_add(&s->n, 1, __ATOMIC_RELAXED);
}

static inline void ariel_call_end(struct ariel_call_timer *t)
{
	if (!t->timed)
		return;
	uint64_t d = __builtin_ia32_rdtsc() - t->t0;
	__atomic_fetch_add(&t->s->ticks, d, __ATOMIC_RELAXED);
	uint64_t m = __atomic_load_n(&t->s->max, __ATOMIC_RELAXED);
	while (d > m && !__atomic_compare_exchange_n(&t->s->max, &m, d, true, __ATOMIC_RELAXED, __ATOMIC_RELAXED))
		;
	if (t->main) {
		__atomic_store_n(&t->s->main_ticks, __atomic_load_n(&t->s->main_ticks, __ATOMIC_RELAXED) + d,
				 __ATOMIC_RELAXED);
		__atomic_store_n(&g_ariel_call_main_cur, t->prev, __ATOMIC_RELAXED);
	}
}

/* the timer alone (a function that logs its calls its own way, sceAgcDriverSubmitDcb) */
#define ARIEL_CALL_TIMED() \
	static struct ariel_call_stat ariel_call_stat_; \
	struct ariel_call_timer ariel_call_timer_ __attribute__((cleanup(ariel_call_end))) = { \
		&ariel_call_stat_, 0, 0, 0, ariel_call_timed() }; \
	if (ariel_call_timer_.timed) { \
		ariel_call_timer_.t0 = __builtin_ia32_rdtsc(); \
		(void)ariel_call_begin(&ariel_call_stat_, __func__, 0, 1); \
		ariel_call_main_begin(&ariel_call_timer_); \
	}

/* calls into Ariel's libraries are logged while the run is being brought up (step 4): the first
 * ARIEL_CALL_LOGGED of each function, then one line that the rest are only counted (a title that
 * calls one function every few microseconds wrote 2.08 M lines, 152 MB, in 120 s: board
 * 20261110-173337-system, title B) */
#define ARIEL_CALL_LOGGED 256
#define ARIEL_CALL_CAPPED(cap, fmt, ...) \
	static struct ariel_call_stat ariel_call_stat_; \
	struct ariel_call_timer ariel_call_timer_ __attribute__((cleanup(ariel_call_end))) = { \
		&ariel_call_stat_, 0, 0, 0, ariel_call_timed() }; \
	do { \
		if (ariel_call_timer_.timed) \
			ariel_call_timer_.t0 = __builtin_ia32_rdtsc(); \
		uint64_t nth_ = ariel_call_begin(&ariel_call_stat_, __func__, (cap), ariel_call_timer_.timed); \
		if (ariel_call_timer_.timed) \
			ariel_call_main_begin(&ariel_call_timer_); \
		if (nth_ < (cap)) \
			printf("[call] %s(" fmt ")\n", __func__, ##__VA_ARGS__); \
		else if (nth_ == (cap) && (cap) == ARIEL_CALL_LOGGED) \
			printf("[call] %s: %u calls logged, the rest only counted\n", __func__, (unsigned)(cap)); \
	} while (0)
#define ARIEL_CALL(fmt, ...) ARIEL_CALL_CAPPED(ARIEL_CALL_LOGGED, fmt, ##__VA_ARGS__)

/* for functions a title calls constantly (locks, TSD): the first ARIEL_HOT_LOGGED calls of each are
 * logged, the rest only counted */
#define ARIEL_HOT_LOGGED 4
#define ARIEL_CALL_HOT(fmt, ...) ARIEL_CALL_CAPPED(ARIEL_HOT_LOGGED, fmt, ##__VA_ARGS__)

/* call_time.c: the [run] summary's table (the ARIEL_CALL_TOP functions with the most time), and
 * one function's figures for the tests (false = never called) */
#define ARIEL_CALL_TOP 20
void ariel_call_time_report(void);
bool ariel_call_time_get(const char *name, uint64_t *n, uint64_t *ns, uint64_t *max_ns);
/* call_time.c, for ariel-run --profile: the `top` functions with the most time since the previous call
 * (their calls, seconds and average in that interval), each line led by `prefix`; one thread only */
void ariel_call_time_interval(const char *prefix, unsigned top);
/* the same for the main thread's own calls (g_ariel_call_main_tp; nothing when it is not set) */
void ariel_call_time_interval_main(const char *prefix, unsigned top);

#endif
