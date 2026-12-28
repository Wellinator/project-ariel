# libkernel: thread cancellation for title D (2026-11-25)

Title D stops at about 70 s with `[trap] the title called libkernel:qBDmpCyGssE (name not known)
from eboot.bin+0x2cebb05 (title thread "main")` (runs `t6`, `t6b` of 2026-11-25).

- **The NID.** `qBDmpCyGssE` is `scePthreadCancel`: the first 8 bytes of SHA-1(name + the NID
  suffix), byte-reversed, base64 (`tools/ps5scan/ps5scan.py`'s `nid()`), the same rule that gives
  `sceKernelCancelSema` = `4DM06U2BNEY` (`nid_table.c`). The name list of title D's dump agrees
  (`private/work/titleD-fakelib/unbound-names.txt`, read only).
- **The call site.** A destructor in the executable (`eboot.bin+0x2cebaed..0x2cebb0c`): it stores
  the base class's vtable, loads the thread handle the object keeps at `+0x10`, calls
  `scePthreadCancel` when it is not null, ignores the return value and clears the field.
  **Board run `c1` (2026-11-25):** the handle is the thread "AsycGameDtaLoad", which the
  title had joined about 100 log lines before (`scePthreadJoin(0x558d51673d40, (nil))`, then
  `scePthreadCancel(0x558d51673d40)`): a cancel of a joined thread, answered ESRCH (open question
  3; AnyPS5 drops the last reference at the join, `PT:1390-1395`), and the title goes on. Run `c1`
  then reached `libSceAvPlayer:sceAvPlayerAddSource` (1,056 graphics buffers, 680 on queue 0x3d;
  `t6` had 268 before the cancel trap), no `refused` line, the kernel log only the known
  stack-depth note.
- **What the title imports.** Of the cancellation family, title D's executable imports only
  `scePthreadCancel`: not `scePthreadSetcancelstate` (`OAmWq+OHSjw`), `scePthreadTestcancel`
  (`LapIb799SSE`), the POSIX forms (`0D4-FVvEikw`, `nYBrkGDqxh8`, `lZzFeSxPl08`) or the cleanup
  handlers (`1xvtUVx1-Sg`, `iWsFlYMf3Kw`, `4ZeZWcMsAV0`, `RVxb0Ssa5t0`) (searched in the
  decrypted executable, 2026-11-25). `pthread_setcanceltype` (`2dEhvvjlq30`) was already bound
  (`threads-hb2.md`).

Source: AnyPS5 5e58891 (evidence level 3, read, not copied; paths under
`core/libs/prx/libkernel/`, `PT` = `Pthread/src/Thread.cpp`). FreeBSD's libthr, the base of the
console's libkernel, is the model AnyPS5 follows; where the two may differ it is an open question
below.

## The PS5 behaviour

| Point | Behaviour, source |
|---|---|
| `scePthreadCancel(thread)` | a null handle EINVAL `0x80020016` (`PT:1478`); a handle the registry does not hold ESRCH `0x80020003` (`PT:1480-1482`, `PT:678-685`); otherwise the target's cancel is marked pending and 0 is returned (`PT:1484-1493`). A thread that has finished but is not joined is still registered: 0, no effect (`PT:619-623`, `Pthread.hpp:144`). Cancelling oneself has no special case: 0, acted on at the next cancellation point. |
| Waking the target | after marking it, the caller wakes the condition the target is blocked on (its `cancelWait`) and yields, again and again, until the target has left that wait or is blocked in a wait made during its exit work (`cancelWaitExiting`) (`PT:1484-1492`, `PT:909-919`) |
| Acting on it (`ThreadCancel::Check`) | when the thread is not already exiting, its cancel state is enabled (0) and a cancel is pending (`PT:893-895`), it calls `scePthreadExit(PTHREAD_CANCELED)`, `PTHREAD_CANCELED` = `(void *)1` (`PT:897-899`, `Pthread/include/Cancel.hpp:13`) |
| The exit | `exiting` set first, so a cancel never acts twice (`PT:1404`); the cleanup handlers LIFO (`PT:1405`, `1505-1511`); then the thread destructors, the key destructors, the return value published and joiners woken (`PT:871-891`): Ariel's `scePthreadExit` already does the last four in that order |
| Cancellation points | `scePthreadCondWait` / `Timedwait` (`Pthread/src/Cond.cpp:152, 165`: a pending cancel returns at once from the wait; the thread exits holding the mutex; since 2026-12-23 Ariel follows FreeBSD instead of `Cond.cpp:122-127`: a thread already given a wakeup returns 0 and the cancel stays pending, `research/clean-room/title-i-libkernel.md` D1); `scePthreadJoin` (`PT:1319`, before; `PT:1346-1353`, in the wait, the join mark cleared); the POSIX `sem_wait` / `sem_timedwait` (`Pthread/Posix/Sem.cpp:104-115, 154`); POSIX `sleep` (`Posix/Thread.cpp:522-535`), `usleep`, `nanosleep`, `_nanosleep` (`Time/Time.cpp:342-359, 399-412`: woken in the sleep; a sleep of at most 1 ms is checked only before and after, `Time/include/SleepWake.hpp:8`); `sceKernelUsleep`, `sceKernelNanosleep`, `sceKernelSleep` checked before and after, never woken (`Time.cpp:361-369, 394-396, 905`); `scePthreadTestcancel` (`PT:1617-1619`) |
| Not cancellation points (AnyPS5) | mutex lock, event flags, `sceKernelWaitEqueue`, `read` / `write`, sockets, `poll` / epoll (a tree-wide search finds no `ThreadCancel` use there) |
| Cancel state and type | state 0 enabled at the start; `scePthreadSetcancelstate` / `setcanceltype` act on a pending cancel only under the asynchronous type (`PT:1590-1615`); AnyPS5 has no asynchronous interruption |

## Ariel's model

- **The cancel record** lives in the target's PS5 thread object (`struct ps5_thread`,
  `pthread_thread.c`), under its lock: `cancel_pending`, `exiting`, and the wait the thread is
  blocked in (`cancel_wait`: the glibc condition variable it sleeps on, and whether the wait was
  made during the exit work). The canceller only touches the target's object, never its TLS.
- **The cancel state** is always enabled: no title imports `scePthreadSetcancelstate`, so no
  field is added for it (the row that binds it adds the field). The recorded `cancel_type`
  changes nothing, as in AnyPS5.
- **Cleanup handlers**: none can be pushed (the push/pop rows are not bound), so the cancel exit
  is `scePthreadExit((void *)1)` exactly. The rows that bind them run them first.
- **Waking**: the same as the source. Each cancellation point registers the glibc condition it is
  about to wait on, checks the pending flag, waits, clears the registration and checks again.
  `scePthreadCancel` marks the target, then broadcasts the registered condition and yields in a
  loop until the registration is gone or belongs to the exit work. A broadcast on the title's
  condition variable wakes its other waiters spuriously, as the source's `NotifyAll` does;
  every PS5 condition wait may return spuriously.
- **The sleeps** that the source wakes (`sleep`, `usleep`, `nanosleep`, `_nanosleep`, above
  1 ms) wait on a per-thread condition with a monotonic deadline instead of `clock_nanosleep`,
  so a cancel can wake them; the others keep `clock_nanosleep` and check before and after.
- **The log** names the target and its state: `[thread] cancel <handle> "<name>": pending
  (running | finished, no effect)` (ESRCH and EINVAL answers print only the `[call]` line), and when the target acts on it `[thread] <handle> "<name>"
  ends by cancellation in <point>`.

## Open questions

1. FreeBSD's libthr makes `read`, `write`, `connect`, `accept`, `recv*`, `send*`, `poll`,
   `select` cancellation points through its libc interposers; whether the console's
   `sceNetRecv` / `sceNetEpollWait` (libSceNet) are is not in a source. Ariel follows AnyPS5:
   they are not. If title D's thread is blocked there, the cancel stays pending and the run log
   shows it (no "ends by cancellation" line).
2. A cancel pending under the asynchronous type: FreeBSD interrupts the thread with a signal;
   AnyPS5 does nothing. Ariel follows AnyPS5 (no title sets the type to 2 so far).
3. A cancel of a thread that has already been joined, or that was detached and has finished:
   Ariel keeps such threads registered (`threads_lifecycle_tls-model.md`) and answers ESRCH, as
   AnyPS5's dropped last reference does (`PT:984-995, 1131, 1163, 1390-1395`). On the console
   the handle may be freed memory; title D's only call is this case (run `c1`).
