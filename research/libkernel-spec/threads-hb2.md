# Lot hb2: libkernel threads and semaphores for the apps H installs (2026-11-18)

Part III import coverage, class A (`research/import-coverage/functions-class-a.md`; the apps and their labels:
`libc-hb1.md`). This lot: the 27 libkernel rows with POSIX names that Hc (the N64
recompilation) imports and that stopped it at `sem_init`; all but six are imported by Hb too.
Code: `system/libs/pthread_thread.c`, `system/libs/pthread_sync.c` (a field in
`system/libs/process.h`); 27 rows in `nid_table.c` (each name hashed with
`tools/ps5scan/ps5scan.py`'s `nid()`, equal to the import; the `test_nid` check covers them).
Tests: `system/test_threads.c`, `system/test_sync.c`.

Source: AnyPS5 5e58891 (evidence level 3, read, not copied; paths under
`core/libs/prx/libkernel/`). The POSIX names return the bare FreeBSD errno of the sce call they
wrap (`Pthread/Posix/Common.hpp:19-21`); the semaphores follow POSIX instead: 0, or -1 with the
title's errno.

## Functions

| Function | NID | Behaviour, source |
|---|---|---|
| `pthread_getschedparam` | `FIs3-UQT9sg` | the libScePosix row's function, now also bound in libkernel (batch 2, `batch2.md`) |
| `pthread_setschedparam` | `Xs9hdiD7sAA` | the same |
| `pthread_attr_getdetachstate` | `VUT1ZSrHT0I` | 0 or 1. A null or unknown attribute EINVAL, a null output EINVAL (`Posix/Attr.cpp:15-25, 56-60`) |
| `pthread_attr_getinheritsched` | `oLjPqUKhzes` | 4 (inherit) by default, 0 explicit (`Attr.cpp:68-72`; `include/Pthread.hpp:105-106`) |
| `pthread_attr_getschedparam` | `qlk9pSLsUmM` | the priority, 700 by default (`Attr.cpp:74-80`) |
| `pthread_attr_getschedpolicy` | `RtLRV-pBTTY` | 1 FIFO by default (`Attr.cpp:82-86`) |
| `pthread_attr_getscope` | `e2G+cdEkOmU` | 2 (system) by default (`Attr.cpp:88-92`; `Pthread.hpp:107-108, 130`) |
| `pthread_attr_getstackaddr` | `DxmIMUQ-wXY` | the stack's lowest byte: NULL by default, the address `pthread_attr_setstack` gave, or the thread's after `scePthreadAttrGet` (`Attr.cpp:101-105`) |
| `pthread_attr_getstacksize` | `0qOtCR-ZHck` | 64 KiB by default (`Attr.cpp:107-111`) |
| `pthread_attr_setinheritsched` | `7ZlAakEf0Qg` | 0 or 4, anything else ENOTSUP (45) (`Attr.cpp:134-140`) |
| `pthread_attr_setschedparam` | `euKRgm0Vn2M` | a null parameter ENOTSUP; outside 256..767 under FIFO / RR ENOTSUP, any value under policy 2 (`Attr.cpp:142-153`) |
| `pthread_attr_setschedpolicy` | `JarMIy8kKEY` | 1..3, anything else ENOTSUP (`Attr.cpp:155-160`): 2 (FreeBSD's `SCHED_OTHER`) is accepted here, while `scePthreadAttrSetschedpolicy` takes only 1 and 3 (`threads_lifecycle_tls-attr.md`); the same attribute object holds either |
| `pthread_attr_setscope` | `xesmlSI-KCI` | 0 or 2, anything else EINVAL (`Attr.cpp:162-167`); recorded only (every Ariel thread is a host thread) |
| `pthread_attr_setstack` | `-SrbXpGR1f0` | a null address or fewer than 16384 bytes EINVAL; the address and size recorded (`Attr.cpp:175-178`, `src/Attr.cpp:237-242`) |
| `sched_get_priority_min` | `m0iS6jNsXds` | 256 for policy 1 or 3, else -1 and errno EINVAL (`System/src/Process.cpp:253-255, 1001-1007`) |
| `sched_get_priority_max` | `CBNtXOoef-E` | 767, the same rule (`Process.cpp:993-999`) |
| `pthread_setcanceltype` | `2dEhvvjlq30` | 0 deferred or 2 asynchronous, else EINVAL; the old type written when asked; per thread, 0 at the start (`src/Thread.cpp:1604-1615`, `include/Cancel.hpp:11-12`) |
| `pthread_condattr_init` | `mKoTx03HRWA` | the sce object (clock 0); a null slot EINVAL (`Posix/Cond.cpp:70-73`) |
| `pthread_condattr_destroy` | `dJcuQVn6-Iw` | the slot cleared; an unknown attribute EINVAL (`Cond.cpp:66-68`) |
| `pthread_condattr_setclock` | `EjllaAqAPZo` | 0, 1, 2 or 4, else EINVAL (`src/Cond.cpp:220-227`) |
| `sem_init` | `pDuPEf3m4fI` | a null `sem_t` or a value above 0x7fffffff EINVAL; `pshared` ignored; the first 8 bytes of the title's `sem_t` get the object's pointer (`Posix/Sem.cpp:34, 119-126`) |
| `sem_destroy` | `cDW233RAwWo` | an unknown `sem_t` EINVAL; the first 8 bytes become 0 (`Sem.cpp:128-134`) |
| `sem_wait` | `YCV5dGGBcCo` | blocks until the count is above 0, takes one (`Sem.cpp:104-115, 136-140`) |
| `sem_trywait` | `WBWzsRifCEA` | a zero count EAGAIN (35) (`Sem.cpp:142-149`) |
| `sem_timedwait` | `w5IHyvahg-o` | a count already there is taken before the time is read; a null time waits without a deadline; a `tv_nsec` outside 0..999999999 EINVAL; the deadline is on the realtime clock, ETIMEDOUT (60) at it, at once when it is past (`Sem.cpp:151-165`, `Posix/Common.hpp:28-45`) |
| `sem_post` | `IKP8typ0QUk` | at 0x7fffffff EOVERFLOW (84), the count kept; one waiter woken (`Sem.cpp:174-181`) |
| `sem_getvalue` | `Bq+LRV-N6Hk` | the count (never negative); a null output EINVAL (`Sem.cpp:183-189`) |

## Ariel's model and its deviations

- **A title-supplied stack is used as it is** (option A below, approved 2026-11-18; until then
  creating such a thread stopped the run). The thread runs on the title's buffer, with no
  guard page; glibc's TCB and the loader's TLS block stay on a small host stack of Ariel's.
- **Cancellation type.** Recorded per thread in `struct ariel_thread` (`cancel_type`, the
  loader's TLS block, never a `__thread`); it changes nothing: thread cancellation
  (`scePthreadCancel`, bound since 2026-11-25) acts only at the cancellation points, as AnyPS5
  does with either type (`threads-cancel.md`, open question 2).
- **Condition clocks 1 and 2** (virtual, profiling) are accepted and stored; a cond made with one
  waits its POSIX deadline on the realtime clock (only 4 waits on the monotonic one). AnyPS5 does
  the same through its realtime branch; what the console does is not in a source.
- **The semaphore object** is Ariel's (a glibc mutex and cond, the count, a magic word); the
  `sem_t` slot holds only its pointer, as AnyPS5. A slot whose pointer is not an Ariel object
  with the magic is EINVAL; a garbage non-zero pointer is read (as in AnyPS5).
- **`sem_destroy` with waiters** is undefined in POSIX; AnyPS5 frees the object under them.
  Ariel clears the magic and the slot but keeps the memory (the waiters stay blocked, never
  touching freed memory) and prints a warning.
- **Not in this lot:** named semaphores (`sem_open`, `sem_close`, `sem_unlink`,
  `sem_setname`), `sem_reltimedwait_np`; the rows only Hb imports (`pthread_attr_getstack`,
  `pthread_kill`, `pthread_rwlock_timedrdlock` / `timedwrlock` / `tryrdlock`, the libkernel
  `pthread_rwlock_trywrlock`).

## Tests and controls

- `test_threads`: each attribute row's default, its setters' accepted and refused values with
  the bare errno, null output and unknown attribute EINVAL, `setstack`'s bounds and the address
  and size read back; two threads on a 64 KiB title buffer (return and `scePthreadExit`)
  checked as in option A's test below, with control 3;
  `sched_get_priority_*` with errno; `pthread_setcanceltype`'s old type and per-thread start
  value. Control 2: glibc's own default scope is 0 on Linux; the default-scope check would fail
  on it (seen).
- `test_sync`: `condattr` setclock's accepted and refused ids (POSIX and sce), a cond made with
  clock 4 waits its deadline on `CLOCK_MONOTONIC` (about 50 ms, not at once as the realtime
  reading would); every semaphore call's result and errno (EINVAL, EAGAIN 35, ETIMEDOUT 60,
  EOVERFLOW 84), the 8-byte slot (the next 8 bytes a sentinel, untouched), a wait woken by a post
  from another thread, a timed wait woken before its deadline, destroy clearing the slot.
  Control 2: glibc's own `sem_trywait` gives Linux EAGAIN 11; read as the title's errno the
  EAGAIN 35 check would fail on it (seen).
- `make -C system check` green (151 sync, 209 thread expectations).

## Open points

1. Running a thread on the title's own stack: **done**, option A (below). Still open: how deep
   Ariel's own paths go on a title stack against the console's libraries (a very small title
   stack could overflow where the console's would not; `ARIEL_STACK_MARGIN` open question 2).

## Threads on a title-supplied stack (open point 1)

Status: **approved A** (the author: "Prossiga", 2026-11-18, a bare "prossiga" = the
recommendation). Seen on the board: Hc's first thread asks for 0x200000 bytes at 0x400004000,
inside direct memory it mapped (Board, below).

Facts, with sources:

- **FreeBSD** (`lib/libthr/thread/thr_create.c`, main, read 2026-11-18; the base of the PS5's
  libkernel): a user stack is passed unchanged to the kernel (`create_stack` marks it
  `THR_STACK_USER` and zeroes the guard size; `thr_new`'s `stack_base` / `stack_size` are the
  attribute's). The thread's TCB is not on the stack: it is the `tls_base` handed to `thr_new`,
  made by `_tcb_ctor` in `_thr_alloc` (`thr_list.c`). So on the console the whole buffer is the
  title's stack, with no guard page.
- **glibc** (`nptl/allocatestack.c`, master, read 2026-11-18): with a user stack, glibc puts its
  `struct pthread` and the static TLS at the top of the buffer and the stack below; no guard
  page; EINVAL when the buffer is smaller than the static TLS plus 4096 bytes. In `ariel-run`
  the static TLS includes the loader's 64 KiB block (`g_title_tls`).
- **AnyPS5** 5e58891, Linux (`Pthread/src/Thread.cpp:1244-1264, 287-310, 1141-1144`): the
  title's address is not used; it maps its own stack of the title's size plus a host reserve and
  reports that one as the thread's stack.
- **Ariel today**: a glibc-mapped host stack of the title's size + `ARIEL_STACK_MARGIN` +
  `TLS_RESERVE`; the stack reported is the title-sized band below `thread_start`.

Options:

- **A (recommended, the FreeBSD model): run on the title's memory, the TCB and TLS off it.** The
  glibc thread starts on a small host stack of Ariel's (glibc's TCB, the loader's TLS block,
  `thread_start`'s frames); `thread_start` switches `rsp` to the top of the title's buffer
  through a small assembly trampoline (`ariel_call_on_stack`; its unwind information keeps the
  caller's frame in `rbp`, so a walk from the title's frames continues into `thread_start` as on
  any other thread), runs the entry, the exit work and the `scePthreadExit` return point on
  it, and switches back. The return value is published and joiners woken only after the switch
  back (a joiner may free the buffer as soon as its join returns). `pthread_attr_getstack`, `scePthreadAttrGet` and `sceKernelIsStack` give
  the title's own range; nothing outside it is written. Cost: Ariel's library code the title
  calls runs on the title's stack, as the console's libraries do, but Ariel's paths (glibc
  underneath) may be deeper than the console's, so a very small title stack could overflow where
  the console's would not (the size is logged at create; measured later, `ARIEL_STACK_MARGIN`
  open question 2). No guard page, as on FreeBSD.
- **B: glibc's own `pthread_attr_setstack` on the title's buffer.** The least code, but glibc
  writes its TCB and over 64 KiB of static TLS into the top of the title's memory: the title
  gets less than it asked for, anything it keeps there is overwritten, and small stacks are
  refused. Not the console's behaviour.
- **C: AnyPS5's: ignore the address, give the thread an Ariel stack of that size.** What Ariel
  does without `setstack`; the title's buffer stays unused and the stack reported is not the one
  it gave, so a title that checks its range, or keeps data at its top, sees something else.

Test for A (`test_threads`, a control included): a thread created on a buffer sees its frame
address inside `[addr, addr + size)`; `sceKernelIsStack` on a local and `scePthreadAttrGet` give
that range; sentinels just above and below the buffer stay untouched; the return value,
`scePthreadExit` from the title's stack and the thread_local destructors work. Control: a thread
created without the buffer (option C's behaviour) must fail the frame-inside check.

Done (A): `test_threads` 238 expectations, control 3 seen; `make -C system check` green.

## Board

2026-11-18, the author present, deployed the 2026-11-18 commit (`20261118-212845-system`): Hc headless
(`ariel-run --until-trap --run-for 25`) gets past `sem_init` (four semaphores, initial value 0)
and stops at its first `scePthreadCreate`, through `pthread_create`, on a title-supplied stack:
0x200000 bytes at 0x400004000, inside the direct memory it had just mapped (CPU and GPU, prot
0x3). The `ariel_stop` is the designed one; open point 1 is Hc's next step. 91 functions and 4
data objects remain unbound in its imports.

Then, with option A (deployed the 2026-11-18 commit, `20261118-214602-system`): the thread is created on the
title's 0x200000 bytes ("the title's own" in the create line) and Hc's main runs on it: it opens
its log, prints its banner and stops later in `fflush` on a FILE pointer Ariel does not know
(libSceLibcInternal, not this lot; `TODO/part3-title-h-installs.md`).
