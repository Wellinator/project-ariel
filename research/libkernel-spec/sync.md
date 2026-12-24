# libkernel spec: sync

Scope: the 20 libkernel synchronisation functions the two titles import (event queues, user
events, event flags, semaphores, wait/wake on an address), as the title loader of
`sdk/PROPOSAL-title-loader.md` (option 5A, the NID table) will have to supply them. Sources, both
read only and both evidence level 3 per `docs/PS5-ALIGNMENT.md`: AnyPS5 commit `6c1efc7`
(GPL-2.0-only; read as a reference, no code copied) and Kyty commit `4733b7e`. Paths are relative
to each tree's root. Nothing here was run on a PS5 or on the board; every behaviour below is how
the emulators model it.

## Cross-cutting facts

- **Error codes.** A libkernel error is `0x80020000 | errno`, with the errno in **FreeBSD**
  numbering, and 0 (`SCE_OK`) is success (AnyPS5 `core/libs/prx/libkernel/KernelErrors.hpp:4-6`;
  Kyty `source/emulator/include/Emulator/Libs/Errno.h:197-284`, which lists the same values as
  literal constants). The ones this group returns: EPERM `0x80020001`, ENOENT `0x80020002`, ESRCH
  `0x80020003`, EBADF `0x80020009`, ENOMEM `0x8002000C`, EACCES `0x8002000D`, EFAULT `0x8002000E`,
  EBUSY `0x80020010`, EINVAL `0x80020016`, EAGAIN `0x80020023` (FreeBSD EAGAIN 35), ETIMEDOUT
  `0x8002003C` (60), ENAMETOOLONG `0x8002003F`, ECANCELED `0x80020055` (85) (AnyPS5
  `KernelErrors.hpp:8-105`, `EventFlag/src/EventFlag.cpp:23-32`; Kyty `Errno.h:101,128,153`). These
  functions return the code itself; they do not set errno. Linux errno numbers differ from
  FreeBSD's, so Ariel never passes a Linux errno through: it maps each case to the FreeBSD value.
- **Timeouts.** `KernelUseconds` is `unsigned int`, microseconds (AnyPS5
  `core/libs/SceTypes.hpp:38`; Kyty `include/Emulator/Kernel/Pthread.h:56`). Every wait takes a
  pointer: null = wait forever. For event flags, semaphores and SyncOnAddress the pointer is
  in/out and receives the time left (0 after a timeout); for `sceKernelWaitEqueue` it is `const`
  and 0 means "poll". Waits are relative, monotonic in both sources (AnyPS5 `TimedWait`
  deadlines; Kyty `Core::Timer`).
- **Handles.** An event queue (`KernelEqueue`) is a 64-bit integer in AnyPS5 (`SceTypes.hpp:40`;
  a counter starting at 1, `Equeue/Equeue.cpp:75,699`) and an object pointer in Kyty
  (`include/Emulator/Kernel/EventQueue.h:25`). Event flags (`KernelEventFlag`) and semaphores
  (`KernelSema`) are opaque pointers in both (AnyPS5 `SceTypes.hpp:193-194`; Kyty
  `Semaphore.h:15`, `EventFlag.h:15`). All are 8 bytes to the title; Ariel may choose the value.
  AnyPS5 validates event-flag and equeue handles through a registry (an unknown one gives
  ESRCH / EBADF); semaphores are dereferenced as pointers. Ariel should validate all of them.
- **Names.** Event flag, semaphore and equeue names are C strings kept for debugging; event flag
  names must be shorter than 32 bytes (AnyPS5 `EventFlag.cpp:39,156`).
- **Linux primitives.** All four object kinds are PS5 state machines (counts, patterns, cancel
  generations, per-waiter ordering), so each is a small Ariel object guarded by a mutex, and the
  blocking is a futex-backed wait: a `pthread_cond_t` with `CLOCK_MONOTONIC`
  (`pthread_condattr_setclock`), or a per-waiter futex word where a waiter must be woken
  individually. POSIX `sem_t` does not fit (no `need` > 1, no maximum, no cancel); eventfd and
  epoll only matter when an equeue must also wait on a kernel fd (DRM vblank/flip, amdgpu fences),
  which is the VideoOut / Agc groups' concern, not these functions'.

## Summary

| Function | Library | Used by | Class | Ariel on Linux (one line) |
|---|---|---|---|---|
| sceKernelCreateEqueue | libkernel | A exe | adapt | New kevent table + mutex + monotonic condvar; returns a 64-bit handle |
| sceKernelDeleteEqueue | libkernel | A exe | adapt | Unregister, drop all events, wake waiters (they return EBADF) |
| sceKernelWaitEqueue | libkernel | A exe | adapt | Collect triggered events into the title's array; condvar wait; ETIMEDOUT on 0 events |
| sceKernelAddUserEventEdge | libkernel | A exe | adapt | Add (id, EVFILT_USER -11) with EV_ADD\|EV_CLEAR |
| sceKernelTriggerUserEvent | libkernel | A exe | adapt | Mark (id, -11) triggered, data/udata = argument, notify |
| sceKernelDeleteUserEvent | libkernel | A exe | adapt | Remove (id, -11); ENOENT if absent |
| sceKernelGetEventFilter | libkernel | A exe | adapt | Return `ev->filter` (int16 at offset 8) |
| sceKernelGetEventId | libkernel | A exe | adapt | Return `ev->ident` (uintptr at offset 0) |
| sceKernelCreateEventFlag | libkernel | A, B exe | adapt | 64-bit pattern + FIFO waiter list under a mutex |
| sceKernelSetEventFlag | libkernel | A, B exe | adapt | OR bits, satisfy and clear for waiters in order, broadcast |
| sceKernelWaitEventFlag | libkernel | A, B exe | adapt | AND/OR match, CLEAR_ALL/CLEAR_PAT, timed condvar wait |
| sceKernelCancelEventFlag | libkernel | A, B exe | adapt | Set pattern, bump cancel generation, waiters return ECANCELED |
| sceKernelCreateSema | libkernel | A exe | adapt | Count/max + FIFO or priority waiter queue under a mutex |
| sceKernelSignalSema | libkernel | A exe | adapt | Add count (EINVAL past max), hand tokens to queued waiters |
| sceKernelWaitSema | libkernel | A exe | adapt | Take `need` tokens or queue and wait (timeout in/out) |
| sceKernelDeleteSema | libkernel | A exe | adapt | Mark deleted, wake waiters (EACCES), wait for them, free |
| sceKernelSyncOnAddressWait | libkernel | A libc.prx | adapt | Address-keyed waiter table; compare 32-bit value, EAGAIN if it differs |
| sceKernelSyncOnAddressWait32 | libkernel | A libc.prx | adapt | Same as Wait (32-bit compare) |
| sceKernelSyncOnAddressWait64 | libkernel | A libc.prx | adapt | Same table, 64-bit compare (a futex cannot compare 64 bits) |
| sceKernelSyncOnAddressWake | libkernel | A libc.prx | adapt | Wake up to `count` waiters on the address (at least one), return how many |

## Event queues

The model in both sources is FreeBSD's kqueue held in user space: a queue holds events keyed by
(`ident`, `filter`); a producer "triggers" one; `sceKernelWaitEqueue` copies triggered events out
and then, by the event's flags, deletes it (`EV_ONESHOT`), disables it (`EV_DISPATCH`), resets it
(`EV_CLEAR`) or leaves it triggered (level) (AnyPS5 `Equeue/Equeue.cpp:296-351`).

**Event record** (`KernelEvent`, AnyPS5 `core/libs/SceTypes.hpp:64-71`; Kyty
`include/Emulator/Kernel/EventQueue.h:31-39`, identical): `uintptr_t ident; int16_t filter;
uint16_t flags; uint32_t fflags; intptr_t data; void* udata;`. Offsets by natural alignment of
that declaration: ident 0, filter 8, flags 10, fflags 12, data 16, udata 24; size 32. This is
FreeBSD's pre-12 `struct kevent` (FreeBSD semantics, not checked in a source).

**Filters** (AnyPS5 `Equeue/Equeue.hpp:21-28`; Kyty `EventQueue.h:13-20`): READ -1, WRITE -2,
VNODE -4 (Kyty calls it FILE), TIMER -7, USER -11, VIDEO_OUT -13, GRAPHICS -14 (Kyty only),
HRTIMER -15, AMPR -25 (AnyPS5 only). **Flags** (AnyPS5 `Equeue.hpp:30-41`): EV_ADD 0x1, EV_DELETE
0x2, EV_ENABLE 0x4, EV_DISABLE 0x8, EV_ONESHOT 0x10, EV_CLEAR 0x20, EV_RECEIPT 0x40, EV_DISPATCH
0x80, EV_FORCEONESHOT 0x100, EV_ERROR 0x4000, EV_EOF 0x8000.

Implemented 2026-11-07 in `system/libs/kernel_equeue.c` (test `system/test_equeue.c`, 55
expectations and a control), as below; the report order is the queue's list order (the order of
adding), Kyty's, not AnyPS5's move-to-back. On the board since `20261107-181539-system`.

### sceKernelCreateEqueue

- Signature: `int sceKernelCreateEqueue(KernelEqueue* eq, const char* name)`.
- PS5 (as modelled): creates an empty queue, stores the name, writes the handle.
- Errors: EINVAL if `eq` or `name` is null (both sources).
- Ariel: allocate the queue object (event list, mutex, `CLOCK_MONOTONIC` condvar), register it
  in a handle table, return a nonzero 64-bit handle.
- Sources: AnyPS5 `core/libs/prx/libkernel/Equeue/Equeue.cpp:691-704`; Kyty
  `source/emulator/src/Kernel/EventQueue.cpp:192-208`.

### sceKernelDeleteEqueue

- Signature: `int sceKernelDeleteEqueue(KernelEqueue eq)`.
- PS5 (as modelled): removes the handle, runs each event's delete hook, empties the queue and
  wakes every waiter; a waiter then returns EBADF (AnyPS5). Kyty frees the object at once.
- Errors: EBADF for an unknown handle (AnyPS5) or a null one (Kyty).
- Ariel: unregister under the table lock, mark the queue closed, broadcast; waiters see `closed`
  and return EBADF; free when the last reference goes (a reference count, not Kyty's immediate
  free, since a waiter may still hold it).
- Sources: AnyPS5 `Equeue.cpp:101-116, 706-719, 743-745`; Kyty `EventQueue.cpp:252-266`.

### sceKernelWaitEqueue

- Signature: `int sceKernelWaitEqueue(KernelEqueue eq, KernelEvent* ev, int num, int* out,
  const KernelUseconds* timo)`.
- PS5 (as modelled): copies up to `num` triggered, enabled events into `ev`, writes the count to
  `*out`. `timo` null: block until at least one; `*timo == 0`: poll; otherwise block up to
  `*timo` µs. After copying an event: EV_ONESHOT deletes it, EV_DISPATCH disables and resets it,
  EV_CLEAR resets it (triggered, fflags, data cleared), otherwise it stays triggered and is
  reported again on the next wait (level). AnyPS5 moves reported events to the back of the list,
  a fairness detail; Kyty keeps list order and only calls the reset hook.
- Errors: EBADF (bad or deleted queue), EFAULT (`ev` null), EINVAL (`num < 1`, or `out` null in
  AnyPS5; Kyty aborts on a null `out`), ETIMEDOUT when no event was collected (`*out` = 0), also
  for a poll.
- Ariel: as modelled, under the queue mutex; the blocking is `pthread_cond_timedwait` on
  `CLOCK_MONOTONIC`. Producers inside Ariel (VideoOut flip, GPU end-of-pipe, timers) call one
  internal `trigger(ident, filter, data)` that takes the same mutex and signals; a timer filter is
  evaluated against the clock at each wait, as AnyPS5 does (`Equeue.cpp:118-130, 459-492`).
- Sources: AnyPS5 `Equeue.cpp:296-351, 391-403, 445-495, 721-750`; Kyty `EventQueue.cpp:59-121,
  268-316`.
- Open: the order of several triggered events in one wait is the queue's list order in both
  sources; whether the PS5 orders them by trigger time is not in the sources.

### sceKernelAddUserEventEdge

- Signature: `int sceKernelAddUserEventEdge(KernelEqueue eq, int id)`.
- PS5 (as modelled): adds the event (`ident` = id, `filter` = EVFILT_USER -11, `flags` = EV_ADD |
  EV_CLEAR): edge-triggered, reported once per trigger. The plain `sceKernelAddUserEvent` (not
  imported) is the same without EV_CLEAR and stays reported until deleted. Adding an existing
  (id, filter) updates it in place (AnyPS5 `AddEvent`).
- Errors: EBADF for a bad queue.
- Ariel: insert into the queue's table; notify.
- Sources: AnyPS5 `Equeue.cpp:497-539, 772-790`; AnyPS5 test `core/libs/tests/GuestEqueueEvents.cpp:196-215`
  (edge reported once). Kyty: not in the source (no user-event functions in `EventQueue.cpp`,
  none registered in `src/Libs/LibKernel.cpp:537-543`).

### sceKernelTriggerUserEvent

- Signature: `int sceKernelTriggerUserEvent(KernelEqueue eq, int id, void* udata)`.
- PS5 (as modelled): marks (id, EVFILT_USER) triggered if enabled, and stores the argument in
  both `data` and `udata` of the event record; wakes one waiter.
- Errors: EBADF (bad queue), ENOENT (no such user event).
- Ariel: as modelled; `pthread_cond_broadcast` rather than one wake is safer when several
  threads wait on one queue (AnyPS5 notifies one, `Equeue.cpp:566`).
- Sources: AnyPS5 `Equeue.cpp:541-569, 777-781, 792-794`; Kyty: not in the source.
- Open: `data` receiving the pointer too is AnyPS5's choice; FreeBSD's EVFILT_USER carries
  `fflags`/`data` from the trigger call instead (FreeBSD semantics, not checked in a source).

### sceKernelDeleteUserEvent

- Signature: `int sceKernelDeleteUserEvent(KernelEqueue eq, int id)`.
- PS5 (as modelled): removes (id, EVFILT_USER).
- Errors: EBADF (bad queue), ENOENT (absent; also AnyPS5 test `GuestKernelErrors.cpp:118`).
- Ariel: as modelled.
- Sources: AnyPS5 `Equeue.cpp:608-628, 796-798`; Kyty: not in the source.

### sceKernelGetEventFilter

- Signature: `int sceKernelGetEventFilter(const KernelEvent* ev)`.
- PS5 (as modelled): returns `ev->filter` widened to int.
- Errors: none returned. Null `ev`: AnyPS5 throws, Kyty returns 0.
- Ariel: read the field; return 0 for null (no crash).
- Sources: AnyPS5 `Equeue/src/EventAccessors.cpp:10-15, 35-37`; Kyty `EventQueue.cpp:342-352`
  (implemented but not in Kyty's NID table, `LibKernel.cpp:537-543`).

### sceKernelGetEventId

- Signature: `uintptr_t sceKernelGetEventId(const KernelEvent* ev)`.
- PS5 (as modelled): returns `ev->ident`.
- Errors: none; null as above.
- Ariel: read the field.
- Sources: AnyPS5 `EventAccessors.cpp:39-41`; Kyty `EventQueue.cpp:354-364` (not registered).

## Event flags

**Rewritten clean-room on 2026-12-20** (`research/clean-room/kernel_sync.md` is now the
behaviour of record for event flags and semaphores; where this section and that spec differ, the
spec wins: a cancelled waiter's result is the cancel's `set` value, EPERM leaves the result
untouched, the priority attribute orders waiters by priority, the event-flag attribute is checked
before the name length, no fixed object limit). The text below is the 2026-11-07 history.

**Implemented (2026-11-07, `system/libs/kernel_sync.c`, test `system/test_ksync.c`):** create,
delete, set, clear, cancel, poll and wait for event flags; create, delete, signal, poll, wait and
cancel for semaphores, as this section and the next describe (AnyPS5's reading wherever the two
sources differ), with a registry so every handle is checked (ESRCH for an unknown or deleted one).
Beyond the table above: `sceKernelClearEventFlag` (title A's `Il2cppUserAssemblies.prx`) ANDs the
pattern with its argument, so the bits given are kept (AnyPS5 `EventFlag.cpp:250-258`, Kyty
`EventFlag.cpp:214-228`); `sceKernelPollEventFlag` is the wait without blocking (EBUSY with the
pattern when unsatisfied, `EventFlag.cpp:277-298`); `sceKernelDeleteEventFlag` wakes the waiters
(EACCES) and waits for them to leave (`:212-225`); `sceKernelPollSema` takes `need` or answers
EBUSY (`Semaphore.cpp:39-53`); `sceKernelCancelSema` releases every waiter with ECANCELED and
resets the count to `count`, or to the initial count when negative (`:161-178`). Not supplied:
`sceKernelOpenEventFlag` / `CloseEventFlag` (not imported; a SHARED flag is logged).

A 64-bit pattern with waiters. Constants (AnyPS5 `EventFlag/src/EventFlag.cpp:34-43`):
attributes EVF_ATTR_TH_FIFO 0x01, EVF_ATTR_TH_PRIO 0x02, EVF_ATTR_SINGLE 0x10 (one waiter at a
time), EVF_ATTR_MULTI 0x20, EVF_ATTR_SHARED 0x100; wait modes EVF_WAITMODE_AND 0x01,
EVF_WAITMODE_OR 0x02, EVF_WAITMODE_CLEAR_ALL 0x10, EVF_WAITMODE_CLEAR_PAT 0x20. Kyty decodes the
same values by nibble (`source/emulator/src/Kernel/EventFlag.cpp:335-348`).

Where the two sources differ: AnyPS5 decides satisfaction and applies the clear **at set time**,
walking waiters in arrival order, so a CLEAR waiter consumes bits before later waiters are tested
(`EventFlag.cpp:235-245`); Kyty broadcasts and each woken waiter re-tests and clears for itself
(`EventFlag.cpp:122-186, 196-212`), which lets the wake order decide. Ariel follows AnyPS5 (it is
deterministic and matches a FIFO attribute).

### sceKernelCreateEventFlag

- Signature: `int sceKernelCreateEventFlag(KernelEventFlag* ef, const char* name, uint32_t attr,
  uint64_t init_pattern, const void* param)`.
- PS5 (as modelled): creates the flag with `init_pattern`; MULTI allows several waiters; attr 0
  is accepted as single-waiter (AnyPS5; `GuestKernelErrors.cpp:235`). SHARED makes it findable by
  name through `sceKernelOpenEventFlag` (not imported). `param` is ignored (AnyPS5); Kyty aborts
  if it is non-null and accepts only attr 0x10, 0x11, 0x20, 0x21, 0x22 (`EventFlag.cpp:267-294`).
- Errors (AnyPS5): EINVAL (`ef` or `name` null; SINGLE with MULTI; FIFO with PRIO; unknown bits),
  ENAMETOOLONG (name of 32 bytes or more), EPERM (a SHARED flag of that name already exists),
  ENOMEM.
- Ariel: as AnyPS5; the object holds the pattern, a waiter list, a cancel generation, a deleted
  flag, a mutex and one condvar.
- Sources: AnyPS5 `EventFlag.cpp:150-181`; Kyty `EventFlag.cpp:263-301`.
- Open: TH_PRIO ordering is accepted but neither source orders event-flag waiters by priority.

### sceKernelSetEventFlag

- Signature: `int sceKernelSetEventFlag(KernelEventFlag ef, uint64_t bit_pattern)`.
- PS5 (as modelled): pattern |= bits; then each waiter not yet satisfied whose condition now
  holds is marked satisfied, receives the current pattern, and its clear mode is applied
  immediately; broadcast.
- Errors: ESRCH for an unknown or deleted flag.
- Ariel: as modelled; `pthread_cond_broadcast` (or one futex word per waiter).
- Sources: AnyPS5 `EventFlag.cpp:227-248`; Kyty `EventFlag.cpp:196-212, 414-426`.

### sceKernelWaitEventFlag

- Signature: `int sceKernelWaitEventFlag(KernelEventFlag ef, uint64_t bit_pattern, uint32_t
  wait_mode, uint64_t* result_pat, KernelUseconds* timeout)`.
- PS5 (as modelled): AND waits for all `bit_pattern` bits, OR for any. If already satisfied,
  writes the pattern to `*result_pat` (before clearing), applies CLEAR_ALL (pattern = 0) or
  CLEAR_PAT (pattern &= ~bit_pattern), returns. Otherwise queues and waits; `*timeout` gets the
  time left.
- Errors: ESRCH (bad handle), EINVAL (`bit_pattern` 0, neither or both of AND/OR, both clear
  bits), EPERM (single-waiter flag that already has a waiter), ETIMEDOUT (`*result_pat` = current
  pattern), ECANCELED (cancelled during the wait), EACCES (deleted during the wait). On ECANCELED /
  EACCES AnyPS5 writes 0 to `*result_pat`, Kyty writes the pattern.
- Ariel: as AnyPS5, condvar timed wait on `CLOCK_MONOTONIC`.
- Sources: AnyPS5 `EventFlag.cpp:132-146, 300-360`; Kyty `EventFlag.cpp:100-194, 317-364`.
- Open: `*result_pat` after a cancel (0 or the new pattern) differs between the sources.

### sceKernelCancelEventFlag

- Signature: `int sceKernelCancelEventFlag(KernelEventFlag ef, uint64_t set_pattern, int*
  num_wait_threads)`.
- PS5 (as modelled): writes the current waiter count to `*num_wait_threads` (if not null), sets
  the pattern to `set_pattern`, and releases every current waiter with ECANCELED.
- Errors: ESRCH (bad handle).
- Ariel: increment a cancel generation that each waiter captured on entry (AnyPS5's way, no
  spin); broadcast. Kyty instead spins until waiters leave (`EventFlag.cpp:230-261`).
- Sources: AnyPS5 `EventFlag.cpp:260-275`; Kyty `EventFlag.cpp:442-454` (implemented, not
  registered in `LibKernel.cpp:545-550`).

## Semaphores

**Rewritten clean-room on 2026-12-20:** the behaviour of record is
`research/clean-room/kernel_sync.md` (see "Event flags" above); the text below is history.

A counting semaphore with a maximum, multi-token waits, cancel and delete. Attributes: bit 0x01
FIFO, 0x02 priority order, 0x100 also accepted (AnyPS5 `Semaphore/src/Semaphore.cpp:30,33-34`;
its meaning is not named there). Kyty reads 0x01 as FIFO and anything else as not FIFO but keeps
no ordering (`source/emulator/src/Kernel/Semaphore.cpp:241-248`).

### sceKernelCreateSema

- Signature: `int sceKernelCreateSema(KernelSema* sem, const char* name, uint32_t attr, int init,
  int max, void* opt)`.
- PS5 (as modelled): count = `init`, limit = `max`.
- Errors: EINVAL (`name` null, `init < 0`, `init > max`; AnyPS5 also `max <= 0`, bits outside
  0x103, both 0x01 and 0x02; Kyty also a non-null `opt`). Null `sem`: both sources abort.
- Ariel: as AnyPS5; return EINVAL for a null `sem` instead of aborting.
- Sources: AnyPS5 `Semaphore.cpp:25-37`, `Semaphore/include/Semaphore.hpp:17-38`; Kyty
  `Semaphore.cpp:230-255`.

### sceKernelSignalSema

- Signature: `int sceKernelSignalSema(KernelSema sem, int count)`.
- PS5 (as modelled): count += `count`; AnyPS5 then walks the queue in order and hands tokens to
  every waiter whose `need` now fits (a waiter needing more is skipped, not blocking later ones).
- Errors: ESRCH (null), EINVAL (`count <= 0` in AnyPS5; the result would pass `max`, both).
- Ariel: as AnyPS5; broadcast.
- Sources: AnyPS5 `Semaphore.cpp:55-82`; Kyty `Semaphore.cpp:131-154, 325-350`; AnyPS5 test
  `core/libs/tests/GuestKernelErrors.cpp:92-102`.

### sceKernelWaitSema

- Signature: `int sceKernelWaitSema(KernelSema sem, int need, KernelUseconds* time)`.
- PS5 (as modelled): takes `need` tokens at once if available; otherwise queues (FIFO, or by
  thread priority for attr 0x02 in AnyPS5) and waits; `*time` gets the time left.
- Errors: ESRCH (null), EINVAL (`need > max`; `need <= 0` aborts in AnyPS5, EINVAL in Kyty),
  ETIMEDOUT, ECANCELED (`sceKernelCancelSema`), EACCES (deleted).
- Ariel: as AnyPS5; priority order from the Ariel thread's PS5 priority.
- Sources: AnyPS5 `Semaphore.cpp:84-159`; Kyty `Semaphore.cpp:156-228, 271-296`.

### sceKernelDeleteSema

- Signature: `int sceKernelDeleteSema(KernelSema sem)`.
- PS5 (as modelled): marks deleted, wakes waiters (they return EACCES), waits until they have
  left, frees.
- Errors: ESRCH (null).
- Ariel: as modelled, plus a handle table so a stale handle gives ESRCH instead of a
  use-after-free.
- Sources: AnyPS5 `Semaphore.cpp:180-192`; Kyty `Semaphore.cpp:67-88, 257-269`.

## Wait and wake on an address

The PS5 counterpart of Windows `WaitOnAddress` / Linux futex: the title's `libc.prx` uses it to
park threads on a word in its own memory. AnyPS5's own libc shows the pattern for `std` once-init:
wait while the state equals "running", wake all with `INT_MAX` when done
(`core/libs/prx/libSceLibcInternal/InitOnce.cpp:41,48`). Kyty does not implement this family
(no `SyncOnAddress` in its tree).

### sceKernelSyncOnAddressWait

- Signature: `int sceKernelSyncOnAddressWait(uint32_t* address, uint32_t expected,
  KernelUseconds* timeout, const char* name)`.
- PS5 (as modelled): if `*timeout == 0`, returns ETIMEDOUT at once (before reading the address).
  Otherwise, atomically with respect to wakers: if `*address != expected`, returns EAGAIN
  (timeout untouched); else sleeps until a wake on that address or the timeout. On return
  `*timeout` holds the time left (0 after a timeout). `name` is only a label. Wakes are not
  spurious: a waiter only returns 0 after `sceKernelSyncOnAddressWake` picked it.
- Errors: ETIMEDOUT, EAGAIN, EFAULT (null or unreadable address).
- Ariel: one process-wide table of waiters keyed by address (hashed buckets, each a mutex and a
  FIFO list); the value check happens under the bucket mutex, and each waiter sleeps on its own
  futex word (`FUTEX_WAIT_PRIVATE`, relative timeout) or condvar. Unaligned addresses must work
  (AnyPS5 loads them without the alignment requirement, `SyncOnAddress.cpp:186-192`), which a
  futex on the address itself would reject.
- Sources: AnyPS5 `core/libs/prx/libkernel/SyncOnAddress/src/SyncOnAddress.cpp:116-128, 144-173,
  237-264, 788-791`; AnyPS5 test `core/libs/tests/GuestSyncOnAddress.cpp:29-49`.

### sceKernelSyncOnAddressWait32

- Signature: `int sceKernelSyncOnAddressWait32(uint32_t* address, uint32_t expected,
  KernelUseconds* timeout, const char* name)`.
- PS5 (as modelled): identical to `sceKernelSyncOnAddressWait`.
- Ariel: the same function, registered under both NIDs.
- Sources: AnyPS5 `SyncOnAddress.cpp:803-806`.

### sceKernelSyncOnAddressWait64

- Signature: `int sceKernelSyncOnAddressWait64(uint64_t* address, uint64_t expected,
  KernelUseconds* timeout, const char* name)`.
- PS5 (as modelled): as the 32-bit form with a 64-bit compare; the same waiter table (key = the
  address only, not the size), so one wake reaches waiters of any width on that address.
- Ariel: the shared table. A Linux futex compares only 32 bits (futex(2)); waiting on the low half
  of a 64-bit word would lose a wake when only the high half changed, so no direct futex here.
- Sources: AnyPS5 `SyncOnAddress.cpp:808-811, 227-229`.

### sceKernelSyncOnAddressWake

- Signature: `int sceKernelSyncOnAddressWake(void* address, int32_t count)`.
- PS5 (as modelled): wakes up to `count` waiters on `address` in arrival order, and at least one
  even if `count <= 0`; returns the number woken (0 when none wait). `INT_MAX` wakes all.
- Errors: none modelled.
- Ariel: pop and wake from the bucket's list under its mutex; return the count. This is why the
  table is needed rather than `FUTEX_WAKE` alone: the count must include waiters of every width.
- Sources: AnyPS5 `SyncOnAddress.cpp:266-291, 813-815`; AnyPS5 test `GuestSyncOnAddress.cpp:48,
  103-113`.
- Open: the "at least one even for count <= 0" rule is AnyPS5's; not confirmed elsewhere.
