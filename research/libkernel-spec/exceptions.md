# libkernel spec: exception handlers and raised exceptions

Scope: `sceKernelInstallExceptionHandler`, `sceKernelRemoveExceptionHandler` and
`sceKernelRaiseException`, which title A's `PS5Util.prx` imports from the library
`libkernel_unity` (NIDs `WkwEd3N7w0Y`, `il03nluKfMk`; `Qhv5ARAoOEc` for Remove; all
hash-confirmed). Sources, evidence level 3 per `docs/PS5-ALIGNMENT.md`: AnyPS5 commit `6c1efc7`
`core/libs/prx/libkernel/System/src/Exception.cpp` (GPL-2.0-only; read, no code copied); FreeBSD
`sys/x86/include/ucontext.h:106-166` and `sys/sys/_ucontext.h:34-50` (main branch). Not in Kyty.
Implemented in `system/libs/kernel_exception.c`, tested by `system/test_ksync.c`.

## What the title does with it (observed in the title's code)

`PS5Util.prx+0x1d0` (a function the garbage collector calls) stores a callback and its argument,
then calls `sceKernelInstallExceptionHandler(30, handler)`; a non-zero result prints
`gc_stop_init failure 1 error:%x`. `PS5Util.prx+0x240` calls `sceKernelRaiseException(thread, 30)`
to stop a thread (`thread suspend returned 0x%x` on failure). The handler (`PS5Util.prx+0x210`)
counts the call, checks the signal is 30, and calls the stored callback with
`(context, *(u64 *)(context + 0xf8))`: the interrupted stack pointer, so the collector can scan the
stopped thread's stack. IL2CPP's `SuspendSemaphore` / `ResumeSemaphore` (`sync.md`) are the parking.

## Facts

- **Signals.** A handler may be installed for 1, 4, 8, 10, 11 and 30 (AnyPS5 `Exception.cpp:115`);
  only 30 can be raised (`:116`, `:1456-1457`). Install: EINVAL for another signal or a null
  handler, EAGAIN when one is already installed (`:1430-1438`). Remove: EINVAL for another signal
  (`:1440-1444`). Raise: EINVAL for a signal other than 30, ESRCH for a null or finished thread;
  with no handler installed AnyPS5 aborts (`:1459-1460`): the console's answer is unknown.
- **Handler call.** `handler(int signum, void *ucontext)` on the target thread (`:232-240`).
- **Context.** A FreeBSD-style ucontext with the mcontext at +0x40 (AnyPS5 `:96-111`, with a
  `static_assert` that mc_rsp lands at +0xf8). The mcontext fields up to `mc_ownedfp` are FreeBSD's
  amd64 `mcontext_t` (`ucontext.h:113-151`: mc_rsp at +0xb8). FreeBSD's own ucontext puts the
  mcontext at +0x10 (`_ucontext.h:43-44`), which would put rsp at +0xc8; the title reads +0xf8,
  which confirms the +0x40 offset. The tail after `mc_ownedfp` (LBR from/to, two aux words, a
  104-quadword FP area, fs/gs base, spare) is AnyPS5's reading only (`:85-93`).

## Ariel on Linux

- The raise is `pthread_kill` of a host signal (`ARIEL_RAISE_SIGNAL` = SIGUSR1, as AnyPS5's Linux
  path, `:1095`) to the target's glibc thread, under the thread object's lock so it cannot finish
  in between (`:1316-1323`). The raiser blocks the signal for itself meanwhile. SA_RESTART: an
  interrupted blocking call resumes after the handler.
- The Linux handler builds the PS5 ucontext from the Linux `ucontext_t` (general registers, the
  512-byte FXSAVE image into the FP area), calls the title's handler, and writes the registers
  back (AnyPS5 does the same, `:1097-1146`). errno and the title's FreeBSD errno are preserved.
- **Deferral.** A thread interrupted while it holds one of Ariel's internal locks must not run the
  title's handler, which may call the same library and wait on that lock forever. Ariel's locked
  sections are bracketed (`ariel_defer_begin/end`, `process.h`; a per-thread depth in
  `struct ariel_thread`); a signal arriving inside is recorded and raised again when the outermost
  section ends. Condition waits open the bracket (`ariel_defer_open/close`) so a thread blocked in
  a wait can still be stopped, as on the console. AnyPS5 defers the same way
  (`Time/TimedWait.cpp:455-490`).
- **Covered so far:** `kernel_sync.c` (event flags, semaphores). **Open:** `pthread_sync.c`
  (mutexes, conds, rwlocks), files, memory and the other libraries' locks; the window between
  opening the bracket and glibc releasing the mutex inside `pthread_cond_wait` (a handler using the
  same object there would block).
- **Faults (4, 8, 10, 11):** the handler is recorded and a line is printed; delivery is not supplied
  yet, so a fault still ends the run through the loader's report (`system/loader/trap.c`).

## The title's signal mask (`system/libs/kernel_signal.c`, test `test_threads`)

`_sigprocmask` (libkernel `6xVpy0Fdq+I`, title A's `libc.prx+0x53f6b`, right after the GC installs
its handler), `sigprocmask` and `pthread_sigmask` (libkernel and libScePosix). AnyPS5 models the
title's signals in user space (`System/src/Signals.cpp`), and so does Ariel:
- the mask is a FreeBSD signal set of four 32-bit words (signal n = bit (n - 1) % 32 of word
  (n - 1) / 32, `Signals.cpp:92-94`), per thread in `struct ariel_thread`, and a new thread starts
  with its creator's (`Pthread/src/Thread.cpp:904, 1152`);
- how 1 BLOCK, 2 UNBLOCK, 3 SETMASK (`Signals.cpp:64-66`); another value with a set is EINVAL, a null
  set only reports (`:595`); SIGKILL 9 and SIGSTOP 17 are never blocked (`:35-37`);
- `_sigprocmask` / `sigprocmask`: 0 or -1 with errno; `pthread_sigmask`: the errno, errno untouched
  (`:739-758`);
- it is never applied to the Linux mask (the raise signal and the loader's fault signals stay
  deliverable). Nothing generates a title signal yet: the mask is recorded and reported. Whether
  the console's mask also holds back `sceKernelRaiseException`'s signal 30 (FreeBSD SIGUSR1) is not
  known; AnyPS5 delivers raises regardless of it, and so does Ariel.

## Tests (`test_ksync`)

Install / remove errors; a raise on a spinning PS5 thread runs the handler once, on that thread,
with signal 30 and ctx+0xf8 inside the thread's stack (control: FreeBSD's +0xc8 is not the rsp);
a raise on a joined thread is ESRCH; a raise inside a bracketed section runs only when it ends; a
thread blocked in `sceKernelWaitSema` is stopped, its handler signals another semaphore from
inside the wait, and the wait then goes on and returns 0.
