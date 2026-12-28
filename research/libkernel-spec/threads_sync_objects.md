# libkernel spec: threads_sync_objects

Scope: the 46 pthread synchronisation-object functions the two titles import (mutexes and their
attributes, condition variables, read/write locks, thread-specific data keys, once), in both
spellings: the `scePthread*` names from `libkernel` and the POSIX `pthread_*` names from
`libScePosix`, as the title loader of `sdk/PROPOSAL-title-loader.md` (option 5A, the NID table)
will have to supply them. Sources, both read only and both evidence level 3 per
`docs/PS5-ALIGNMENT.md`: AnyPS5 commit `6c1efc7` (GPL-2.0-only; read as a reference, no code
copied) and Kyty commit `4733b7e`. Nothing here was run on a PS5 or on the board; every behaviour
below is how the emulators model it. Path shorthands: AnyPS5 `P/` = `core/libs/prx/libkernel/Pthread/`;
Kyty `Pthread.cpp` = `source/emulator/src/Kernel/Pthread.cpp`, `Pthread.h` =
`source/emulator/include/Emulator/Kernel/Pthread.h`, `Errno.h` =
`source/emulator/include/Emulator/Libs/Errno.h`, `LibKernel.cpp` = `source/emulator/src/Libs/LibKernel.cpp`.

## Cross-cutting facts

- **Handles are pointers to library-allocated objects, as on FreeBSD.** `PthreadMutex`,
  `PthreadMutexattr`, `PthreadCond`, `PthreadRwlock` are each a pointer to a private struct
  (AnyPS5 `core/libs/SceTypes.hpp:195-205`; Kyty `Pthread.h:48-58`). The title owns an 8-byte slot;
  `*Init` allocates the object and stores its address in the slot (AnyPS5 `P/src/Mutex.cpp:213-227`,
  `P/src/Cond.cpp:229-238`, `P/src/Rwlock.cpp:81-89`; Kyty `Pthread.cpp:731-770`, `1357-1389`,
  `1759-1791`). Kyty pads each object with a `reserved[256]` (`[64]` for attributes) area in front
  (`Pthread.cpp:43-107`); AnyPS5 does not. The object layout is the library's own: the title never
  reads it. (FreeBSD libthr has the same model, `pthread_mutex_t` being `struct pthread_mutex *`:
  FreeBSD semantics, not checked in a source.)
- **Static initializers and sentinels.** A zero slot is a statically initialised object and is
  created on first use. AnyPS5 values: mutex slot `1` = adaptive static initializer, `2` =
  destroyed (`P/src/Mutex.cpp:34-40`, `P/Posix/Mutex.cpp:22-23`); cond slot `1` = destroyed
  (`P/src/Cond.cpp:31-33`); rwlock slot `1` = destroyed (`P/src/Rwlock.cpp:24`). AnyPS5 creates the
  object lazily on lock / wait / signal and swaps it into the slot atomically
  (`P/src/Mutex.cpp:46-65`, `P/Posix/Mutex.cpp:41-50`, `P/src/Cond.cpp:43-55`,
  `P/src/Rwlock.cpp:26-38`). Kyty creates static objects in `PthreadStaticObjects::CreateObject`
  (`Pthread.cpp:404-446`), but only from `MutexLock`, `MutexUnlock`, `CondBroadcast`, `CondWait`,
  `RwlockRdlock/Wrlock/Unlock`; its `MutexTrylock`, `CondSignal`, `CondTimedwait` and the timed
  rwlock calls abort on a zero slot (`Pthread.cpp:830-838`, `1793-1801`, `1841-1851`, `1423-1433`).
  Kyty knows no `1`/`2` sentinels and zeroes the slot on destroy (`Pthread.cpp:785`).
- **Error convention, and how the two spellings differ.** `scePthread*` returns 0 or
  `0x80020000 | errno`, errno in **FreeBSD** numbering (AnyPS5 `core/libs/prx/libkernel/KernelErrors.hpp:4-6`;
  Kyty `Errno.h:197-259`). The POSIX `pthread_*` names return the bare FreeBSD errno as the
  function result and do **not** set `errno` (AnyPS5 `P/Posix/Common.hpp:19-21` takes the low 16
  bits; Kyty `Errno.h:37-46` `POSIX_PTHREAD_CALL`, with `KernelToPosix` at `Errno.h:192-195` sending
  any non-kernel code to `POSIX_EOTHER` 1062). Codes in this group: EPERM 1 (`0x80020001`), EDEADLK
  11 (`0x8002000B`), ENOMEM 12, EFAULT 14, EBUSY 16 (`0x80020010`), EINVAL 22 (`0x80020016`), EAGAIN
  35 (`0x80020023`), ETIMEDOUT 60 (`0x8002003C`) (AnyPS5 `KernelErrors.hpp:8,18,21,23,29,42,67`;
  Kyty `Errno.h:77,82,101,128,208,213,232,259`). Linux numbers differ for exactly the ones that
  matter here (Linux EDEADLK 35, EAGAIN 11, ETIMEDOUT 110, from the kernel's
  `include/uapi/asm-generic/errno.h` / `errno-base.h`), so Ariel never passes a glibc return
  through: it maps each case.
  Beyond the error convention, the two spellings differ in: (1) **timeouts**: the `sce` timed calls
  take a relative `KernelUseconds`, the POSIX ones an absolute `KernelTimespec` (below); (2) the POSIX
  init calls have no `name` argument; (3) null-pointer handling: AnyPS5's POSIX wrappers answer
  EINVAL for a null cond / mutex / key pointer where the `sce` path treats it as a fatal emulator
  error (`P/Posix/Cond.cpp:27-58` vs `P/src/Cond.cpp:44-45`); (4) `pthread_mutex_destroy` on a
  never-used static mutex just zeroes the slot (`P/Posix/Mutex.cpp:56-63`). Otherwise AnyPS5's
  POSIX functions call the `sce` ones (`P/Posix/*.cpp`), and Kyty's do the same
  (`Pthread.cpp:2589-2705`).
- **Timeouts.** `KernelUseconds` is `unsigned int`, microseconds, relative (AnyPS5
  `SceTypes.hpp:38`; Kyty `Pthread.h:56`); AnyPS5 turns it into a `CLOCK_MONOTONIC` deadline
  (`core/libs/prx/libkernel/Time/TimedWait.cpp:554-576`). `KernelTimespec` is `{int64 tv_sec; int64
  tv_nsec}` (`SceTypes.hpp:43-46`). POSIX absolute deadlines are on `CLOCK_REALTIME` (guest clock 0)
  for mutexes and rwlocks (`P/Posix/Mutex.cpp:19,81`, `P/src/Rwlock.cpp` via `P/Posix/Rwlock.cpp:111`)
  and on the cond's own clock for conds (`P/src/Cond.cpp:174-183`); guest clock ids accepted by a
  condattr: 0 realtime, 1 virtual, 2 profiling, 4 monotonic (`P/src/Cond.cpp:221`). Kyty converts
  the relative microseconds into a `timespec` and passes it to the host's **absolute**-deadline
  call (`Pthread.cpp:386-390`, `1435`, `1463`, `1854`), which reads as a deadline in 1970: Ariel
  follows AnyPS5's relative-monotonic reading.
- **Mutex attribute values.** Types: 1 ERRORCHECK, 2 RECURSIVE, 3 NORMAL, 4 ADAPTIVE (AnyPS5
  `P/include/Pthread.hpp:26-31`, `P/src/Mutex.cpp:203-209`); Kyty maps 1 and 2 the same but 3 **and
  4** to its host NORMAL (`Pthread.cpp:684-692`). Default type ERRORCHECK in both (AnyPS5
  `P/include/Pthread.hpp:56`, `P/src/Mutex.cpp:172`; Kyty `Pthread.cpp:648`, default attr built at
  `Pthread.cpp:286-296`). Protocols: 0 NONE, 1 INHERIT, 2 PROTECT (Kyty `Pthread.cpp:713-715`; AnyPS5
  accepts 0..2, `P/Posix/Mutex.cpp:20,178`). AnyPS5 models ADAPTIVE as error-checking plus 2000 spins
  before blocking (`P/include/Pthread.hpp:41,58-61`, `P/src/Mutex.cpp:94-95`). Priority ceilings
  are PS5 priorities 256..767 (`P/Posix/Mutex.cpp:194`).
- **Ariel on Linux, common shape.** Each object is a small Ariel struct allocated from Ariel's heap,
  its address stored in the title's slot; zero and `1` slots are created on first use with a
  compare-and-swap on the slot; destroy writes the sentinel. Underneath: glibc `pthread_mutex_t`
  (NORMAL, or `PTHREAD_PRIO_INHERIT` when the protocol asks), `pthread_cond_t`, futexes; timed waits
  use glibc's `pthread_cond_clockwait` / `pthread_mutex_clocklock` / `pthread_rwlock_clock*lock`
  (glibc 2.30+) with `CLOCK_MONOTONIC` for the `sce` relative form and the mapped clock for the POSIX
  absolute form (guest 0 -> `CLOCK_REALTIME`, 4 -> `CLOCK_MONOTONIC`). Ariel keeps the PS5 owner,
  type and recursion count itself (as AnyPS5 does) so that the type checks and a cond wait on a
  recursive mutex behave as modelled, independent of glibc's type semantics.

## Summary

| Function | Library | Used by | Class | Ariel on Linux (one line) |
|---|---|---|---|---|
| pthread_cond_broadcast | libScePosix | A, B exe+libc | adapt | `scePthreadCondBroadcast`, result as bare errno |
| pthread_cond_init | libScePosix | A exe | adapt | `scePthreadCondInit(c, a, NULL)`, bare errno |
| pthread_cond_signal | libScePosix | A exe | adapt | `scePthreadCondSignal`, bare errno |
| pthread_cond_timedwait | libScePosix | A exe | adapt | Absolute deadline on the cond's clock -> `pthread_cond_clockwait`; ETIMEDOUT 60 |
| pthread_cond_wait | libScePosix | A, B exe+libc | adapt | `scePthreadCondWait`, bare errno |
| pthread_getspecific | libScePosix | A exe | host | Same as `scePthreadGetspecific` |
| pthread_key_create | libScePosix | A exe | host | `scePthreadKeyCreate`, bare errno |
| pthread_mutex_destroy | libScePosix | A exe | adapt | Static slot -> zero; else `scePthreadMutexDestroy`, bare errno |
| pthread_mutex_init | libScePosix | A exe | adapt | `scePthreadMutexInit(m, a, NULL)`, bare errno |
| pthread_mutex_lock | libScePosix | A, B exe+libc | adapt | `scePthreadMutexLock`, bare errno |
| pthread_mutex_trylock | libScePosix | A Il2cppUserAssemblies.prx | adapt | `scePthreadMutexTrylock`, bare errno (EBUSY 16) |
| pthread_mutex_unlock | libScePosix | A, B exe+libc | adapt | `scePthreadMutexUnlock`, bare errno |
| pthread_mutexattr_destroy | libScePosix | A exe | adapt | `scePthreadMutexattrDestroy`, bare errno |
| pthread_mutexattr_init | libScePosix | A exe | adapt | `scePthreadMutexattrInit`, bare errno |
| pthread_mutexattr_setprotocol | libScePosix | A exe | adapt | Record protocol 0..2, bare errno |
| pthread_mutexattr_settype | libScePosix | A exe | adapt | Record type 1..4, bare errno |
| pthread_setspecific | libScePosix | A exe | host | `scePthreadSetspecific`, bare errno |
| scePthreadCondBroadcast | libkernel | A, B exe+libc | adapt | Resolve/create object; `pthread_cond_broadcast` |
| scePthreadCondDestroy | libkernel | A, B libc | adapt | Free object, slot = 1; destroyed -> EINVAL |
| scePthreadCondInit | libkernel | A, B exe+libc | adapt | Allocate object (glibc cond + PS5 clock id), store in slot |
| scePthreadCondSignal | libkernel | A, B libc | adapt | Resolve/create object; `pthread_cond_signal` |
| scePthreadCondTimedwait | libkernel | A, B libc | adapt | Relative usec -> monotonic deadline -> `pthread_cond_clockwait` |
| scePthreadCondWait | libkernel | A, B exe+libc | adapt | Check ownership (EPERM), release fully, `pthread_cond_wait`, restore |
| scePthreadCondattrInit | libkernel | A Il2cppUserAssemblies.prx | adapt | New Ariel condattr object (clock 0 realtime) in the slot (AnyPS5 `P/src/Cond.cpp:203-209`); `scePthreadCondInit` takes its clock, and an attribute Ariel did not make is EINVAL |
| scePthreadCondattrDestroy | libkernel | A Il2cppUserAssemblies.prx | adapt | Free it, clear the slot; unknown EINVAL (`P/src/Cond.cpp:211-218`) |
| scePthreadGetspecific | libkernel | A, B exe+libc | host | `pthread_getspecific(key - 1)` |
| scePthreadKeyCreate | libkernel | A, B exe+libc | host | `pthread_key_create`, return glibc key + 1; cap per open question |
| scePthreadKeyDelete | libkernel | A, B exe+libc | host | `pthread_key_delete(key - 1)`; EINVAL when unknown |
| scePthreadMutexDestroy | libkernel | A, B exe+libc | adapt | EBUSY if owned; free, slot = 2 |
| scePthreadMutexInit | libkernel | A, B exe+libc | adapt | Allocate object from attr (type, protocol), store in slot |
| scePthreadMutexLock | libkernel | A, B exe+libc | adapt | Resolve/create; type checks (EDEADLK); glibc lock; owner/count |
| scePthreadMutexTimedlock | libkernel | A, B libc | adapt | Relative usec -> `pthread_mutex_clocklock(CLOCK_MONOTONIC)`; ETIMEDOUT |
| scePthreadMutexTrylock | libkernel | A, B libc | adapt | Resolve/create; `pthread_mutex_trylock`; EBUSY |
| scePthreadMutexUnlock | libkernel | A, B exe+libc | adapt | EPERM if not owner; count down; glibc unlock |
| scePthreadMutexattrDestroy | libkernel | A, B exe+libc | adapt | Free attr object, slot = 0 |
| scePthreadMutexattrInit | libkernel | A, B exe+libc | adapt | Allocate attr {type 1, protocol 0}, store in slot |
| scePthreadMutexattrSetprotocol | libkernel | A exe | adapt | Record 0..2, else EINVAL |
| scePthreadMutexattrSettype | libkernel | A, B exe+libc | adapt | Record 1..4, else EINVAL |
| scePthreadOnce | libkernel | A, B libc | adapt | Own state machine on the title's int32 (0/2/1), futex wait |
| scePthreadRwlockDestroy | libkernel | A libc | adapt | Free object, slot = 1; zero slot -> OK |
| scePthreadRwlockInit | libkernel | A libc | adapt | Allocate Ariel rwlock object, store in slot; attr ignored |
| scePthreadRwlockRdlock | libkernel | A libc | adapt | Writer-preferring read lock; EDEADLK if caller holds write |
| scePthreadRwlockTimedrdlock | libkernel | A libc | adapt | Same with monotonic deadline; ETIMEDOUT |
| scePthreadRwlockTimedwrlock | libkernel | A libc | adapt | Same with monotonic deadline; ETIMEDOUT |
| scePthreadRwlockTryrdlock | libkernel | A libc | adapt | Non-blocking read; EBUSY |
| scePthreadRwlockTrywrlock | libkernel | A libc | adapt | Non-blocking write; EBUSY |
| scePthreadRwlockUnlock | libkernel | A libc | adapt | Release the caller's write or one read (whoever took it); EPERM with no reader or under another's write |
| scePthreadRwlockWrlock | libkernel | A libc | adapt | Write lock; EDEADLK if caller holds write |
| scePthreadRwlockattrDestroy | libkernel | I exe | adapt | Title I's (2026-12-28), not in the 46: `research/clean-room/title-i-rwlockattr.md` |
| scePthreadRwlockattrInit | libkernel | I exe | adapt | Title I's (2026-12-28), not in the 46: `research/clean-room/title-i-rwlockattr.md` |
| scePthreadSetspecific | libkernel | A, B exe+libc | host | `pthread_setspecific(key - 1, v)`; EINVAL for unknown key |

"exe+libc" = imported by the executable and by the title's `libc.prx`; "libc" = by `libc.prx`
only (`functions.json`).

## Mutex attributes

### scePthreadMutexattrInit
- Signature: `int scePthreadMutexattrInit(PthreadMutexattr *attr)` (AnyPS5 `P/include/Mutex.hpp:35`; Kyty `Pthread.h:69`).
- PS5 (as modelled): allocates an attribute object with type ERRORCHECK (1) and protocol NONE (0) and writes its address to `*attr` (AnyPS5 `P/src/Mutex.cpp:171-178`, fields `P/include/Pthread.hpp:33-39`; Kyty `Pthread.cpp:638-657`).
- Errors: EFAULT if `*attr` cannot be written (AnyPS5); ENOMEM (Kyty).
- Ariel: allocate `{type=1, protocol=0, ceiling, pshared=0}`, store pointer. Null `attr` -> EINVAL (both sources treat it as fatal; Ariel answers rather than aborts).
- Sources: above; NID `F8bUHwAG284` (Kyty `LibKernel.cpp:568`).

### scePthreadMutexattrDestroy
- Signature: `int scePthreadMutexattrDestroy(PthreadMutexattr *attr)` (AnyPS5 `P/include/Mutex.hpp:36`).
- PS5: frees the object and zeroes the slot (AnyPS5 `P/src/Mutex.cpp:180-189`; Kyty `Pthread.cpp:659-676`).
- Errors: EINVAL for a null pointer or zero slot (AnyPS5 `P/src/Mutex.cpp:134-140`).
- Ariel: as modelled.
- Sources: above.

### scePthreadMutexattrSettype
- Signature: `int scePthreadMutexattrSettype(PthreadMutexattr *attr, int type)` (AnyPS5 `P/include/Mutex.hpp:37`).
- PS5: sets type 1..4 (values in Cross-cutting facts) (AnyPS5 `P/src/Mutex.cpp:199-211`; Kyty `Pthread.cpp:678-702`).
- Errors: EINVAL for another value or a bad attr (AnyPS5); Kyty aborts on an unknown type.
- Ariel: record the PS5 type in the attr object.
- Sources: above. Open question: Kyty maps 4 to NORMAL, AnyPS5 to an error-checking adaptive mutex; Ariel follows AnyPS5 (self-relock -> EDEADLK), a board-free unit test can pin it, the PS5 cannot be checked.

### scePthreadMutexattrSetprotocol
- Signature: `int scePthreadMutexattrSetprotocol(PthreadMutexattr *attr, int protocol)` (AnyPS5 `P/include/Mutex.hpp:38`; Kyty `Pthread.h:72`).
- PS5: records protocol 0 NONE / 1 INHERIT / 2 PROTECT; AnyPS5 also resets the ceiling to the maximum `SCHED_RR` priority (AnyPS5 `P/Posix/Mutex.cpp:175-182,242-244`; Kyty `Pthread.cpp:704-729`, which records it and never applies it).
- Errors: EINVAL outside 0..2 (AnyPS5); Kyty aborts.
- Ariel: record. At init, INHERIT -> glibc `PTHREAD_PRIO_INHERIT` (PI futex, no privilege needed); PROTECT is recorded but not applied (a Linux priority ceiling needs real-time scheduling rights and PS5 priorities 256..767 are not Linux ones).
- Sources: above.

### pthread_mutexattr_init / pthread_mutexattr_destroy / pthread_mutexattr_settype / pthread_mutexattr_setprotocol
- Signatures: as the `sce` forms without the prefix (AnyPS5 `P/Posix/Mutex.cpp:152-158,175,207`; Kyty `Pthread.h:183-185`; Kyty has no `setprotocol`).
- PS5: the `sce` function with the result as a bare errno (AnyPS5 `P/Posix/Mutex.cpp:152-158,207-209`; `setprotocol` is the implementation the `sce` form wraps, `P/Posix/Mutex.cpp:175-182,242-244`; Kyty `Pthread.cpp:2687-2705`).
- Errors: EINVAL 22, EFAULT 14 as bare numbers.
- Ariel: call the `sce` implementation, return `code & 0xFFFF`.
- Sources: above; NIDs `dQHWEsJtoE4`, `HF7lK46xzjY`, `mDmgMOGVUqg` (Kyty `LibKernel.cpp:483-485`), `5txKfcMUAok` (not in Kyty).

## Mutexes

### scePthreadMutexInit
- Signature: `int scePthreadMutexInit(PthreadMutex *mutex, const PthreadMutexattr *attr, const char *name)` (AnyPS5 `P/include/Mutex.hpp:39`; Kyty `Pthread.h:73`).
- PS5: allocates a mutex object with the attr's type, protocol and ceiling (default ERRORCHECK when `attr` or `*attr` is null) and stores it in `*mutex`, overwriting whatever was there (AnyPS5 `P/src/Mutex.cpp:213-227`; Kyty `Pthread.cpp:731-770`). AnyPS5 ignores `name`; Kyty keeps it.
- Errors: EINVAL for an out-of-range type in the attr (AnyPS5), for a null `mutex` (Kyty); EAGAIN / ENOMEM from the host (Kyty).
- Ariel: allocate `{glibc mutex (NORMAL, PI if protocol 1), ps5_type, protocol, owner_tid, count, name[32]}`; keep the name for logs.
- Sources: above.

### scePthreadMutexDestroy
- Signature: `int scePthreadMutexDestroy(PthreadMutex *mutex)` (AnyPS5 `P/include/Mutex.hpp:40`).
- PS5: slot `1` (unused adaptive initializer) -> marked destroyed, OK; owned by any thread -> EBUSY; else frees and writes `2` (AnyPS5 `P/src/Mutex.cpp:229-244`). Kyty destroys through the host, frees regardless and zeroes the slot (`Pthread.cpp:772-795`).
- Errors: EINVAL on a destroyed slot or null `*mutex` (Kyty), EBUSY.
- Ariel: as AnyPS5.
- Sources: above.

### scePthreadMutexLock
- Signature: `int scePthreadMutexLock(PthreadMutex *mutex)` (AnyPS5 `P/include/Mutex.hpp:41`).
- PS5: creates a static mutex on first use; a relock by the owner: RECURSIVE counts up, ERRORCHECK and ADAPTIVE -> EDEADLK, NORMAL deadlocks (AnyPS5 treats it as fatal); ADAPTIVE spins before blocking (AnyPS5 `P/src/Mutex.cpp:46-113,246-257`; Kyty `Pthread.cpp:797-828` hands it to the host mutex).
- Errors: EINVAL (destroyed), EDEADLK 11; Kyty also EAGAIN.
- Ariel: resolve/create; Ariel checks owner == self against the PS5 type; then glibc lock; set owner/count.
- Sources: above.

### scePthreadMutexTrylock
- Signature: `int scePthreadMutexTrylock(PthreadMutex *mutex)` (AnyPS5 `P/include/Mutex.hpp:44`).
- PS5: non-blocking; held (also by self, non-recursive) -> EBUSY; recursive owner counts up (AnyPS5 `P/src/Mutex.cpp:92-93,297-299`; Kyty `Pthread.cpp:830-853`, no static creation).
- Errors: EBUSY 16, EINVAL.
- Ariel: resolve/create; `pthread_mutex_trylock`; map EBUSY.
- Sources: above.

### scePthreadMutexTimedlock
- Signature: `int scePthreadMutexTimedlock(PthreadMutex *mutex, KernelUseconds usec)` (AnyPS5 `P/include/Mutex.hpp:43`; not in Kyty).
- PS5: like Lock with a relative deadline in microseconds; a non-recursive owner relocking sleeps the full timeout and returns ETIMEDOUT (AnyPS5 `P/src/Mutex.cpp:285-295`).
- Errors: ETIMEDOUT 60 (`0x8002003C`), EINVAL.
- Ariel: monotonic deadline; `pthread_mutex_clocklock(CLOCK_MONOTONIC)`; map Linux ETIMEDOUT 110 to 60.
- Sources: above. Open question: the self-relock "sleep then ETIMEDOUT" is AnyPS5's model only.

### scePthreadMutexUnlock
- Signature: `int scePthreadMutexUnlock(PthreadMutex *mutex)` (AnyPS5 `P/include/Mutex.hpp:42`).
- PS5: caller must own it (else EPERM); recursive counts down and releases at zero (AnyPS5 `P/src/Mutex.cpp:259-283`; Kyty `Pthread.cpp:855-886`, which also creates a static object here).
- Errors: EPERM 1, EINVAL (destroyed).
- Ariel: as modelled.
- Sources: above.

### pthread_mutex_init / pthread_mutex_destroy / pthread_mutex_lock / pthread_mutex_unlock
- Signatures: `int pthread_mutex_init(PthreadMutex *, const PthreadMutexattr *)`, the others `(PthreadMutex *)` (AnyPS5 `P/Posix/Mutex.cpp:56-93`; Kyty `Pthread.h:171-182`).
- PS5: the `sce` call (init with `name` NULL) with a bare errno. Lock/unlock first create a zero or `1` slot (zero -> ERRORCHECK, `1` -> ADAPTIVE); destroy of a never-used static slot just zeroes it (AnyPS5 `P/Posix/Mutex.cpp:41-50,56-93`; Kyty `Pthread.cpp:2603-2684`).
- Errors: as the `sce` forms, as bare FreeBSD numbers.
- Ariel: shared implementation, return `code & 0xFFFF`.
- Sources: above; NIDs `ttHNfU+qDBU`, `ltCfaGr2JGE`, `7H0iTOciTLo`, `2Z+PpY6CaJg` (Kyty `LibKernel.cpp:479-486`).

## Condition variables

### scePthreadCondInit
- Signature: `int scePthreadCondInit(PthreadCond *cond, const PthreadCondattr *attr, const char *name)` (AnyPS5 `P/include/Cond.hpp:18`; Kyty `Pthread.h:147`).
- PS5: allocates a cond object carrying the attr's clock id (default 0, realtime) and stores it (AnyPS5 `P/src/Cond.cpp:229-238`, `P/include/Pthread.hpp:85-88`; Kyty `Pthread.cpp:1759-1791`).
- Errors: EINVAL for null `cond` (Kyty); EAGAIN / ENOMEM (Kyty, from the host).
- Ariel: allocate `{glibc cond, ps5_clock}`; store in slot.
- Sources: above.

### scePthreadCondDestroy
- Signature: `int scePthreadCondDestroy(PthreadCond *cond)` (AnyPS5 `P/include/Cond.hpp:19`).
- PS5: zero slot -> OK; destroyed -> EINVAL; else frees and writes `1` (AnyPS5 `P/src/Cond.cpp:240-251`). Kyty may return EBUSY from the host and zeroes the slot (`Pthread.cpp:1732-1757`).
- Errors: EINVAL; EBUSY (Kyty only).
- Ariel: as AnyPS5; return EBUSY if Ariel's waiter count is non-zero (FreeBSD semantics, not checked in a source).
- Sources: above.

### scePthreadCondSignal / scePthreadCondBroadcast
- Signatures: `int scePthreadCondSignal(PthreadCond *cond)`, `int scePthreadCondBroadcast(PthreadCond *cond)` (AnyPS5 `P/include/Cond.hpp:20-21`).
- PS5: wakes one / all waiters; a zero slot is created first (AnyPS5 `P/src/Cond.cpp:253-267`; Kyty `Pthread.cpp:1702-1730` broadcast creates static, `1793-1815` signal does not).
- Errors: EINVAL (destroyed).
- Ariel: resolve/create; `pthread_cond_signal` / `pthread_cond_broadcast`.
- Sources: above.

### scePthreadCondWait
- Signature: `int scePthreadCondWait(PthreadCond *cond, PthreadMutex *mutex)` (AnyPS5 `P/include/Cond.hpp:23`).
- PS5: caller must own the mutex (else EPERM; destroyed mutex EINVAL); a recursive mutex is released at every level for the wait and restored after (AnyPS5 `P/src/Cond.cpp:94-104,131-170,281-283`; Kyty `Pthread.cpp:1870-1902`).
- Errors: EPERM 1, EINVAL.
- Ariel: check owner; save count, clear owner; `pthread_cond_wait` on the inner glibc mutex (held once, since Ariel does the recursion itself); restore owner/count.
- Sources: above.

### scePthreadCondTimedwait
- Signature: `int scePthreadCondTimedwait(PthreadCond *cond, PthreadMutex *mutex, KernelUseconds usec)` (AnyPS5 `P/include/Cond.hpp:24`).
- PS5: as Wait with a relative timeout in microseconds; AnyPS5 waits against a monotonic deadline regardless of the cond's clock (`P/src/Cond.cpp:285-287`). Kyty: see the absolute/relative remark in Cross-cutting facts (`Pthread.cpp:1841-1868`).
- Errors: ETIMEDOUT 60, EPERM, EINVAL.
- Ariel: `pthread_cond_clockwait(CLOCK_MONOTONIC, now + usec)`; map 110 -> 60.
- Sources: above.

### pthread_cond_init / pthread_cond_signal / pthread_cond_broadcast / pthread_cond_wait
- Signatures: `int pthread_cond_init(PthreadCond *, const PthreadCondattr *)`; others as `sce` (AnyPS5 `P/Posix/Cond.cpp:31-59`; Kyty `Pthread.h:169-170`).
- PS5: null pointers -> EINVAL 22; otherwise the `sce` call, bare errno (AnyPS5 `P/Posix/Cond.cpp:13-20,31-59`; Kyty `Pthread.cpp:2589-2601` for broadcast and wait only).
- Ariel: shared implementation.
- Sources: above; NIDs `0TyVk4MSLt0`, `2MOy+rUfuhQ` (not in Kyty), `mkx2fVhNMsg`, `Op8TBGY5KHg` (Kyty `LibKernel.cpp:487-488`).

### pthread_cond_timedwait
- Signature: `int pthread_cond_timedwait(PthreadCond *, PthreadMutex *, const KernelTimespec *abstime)` (AnyPS5 `P/Posix/Cond.cpp:46`; not in Kyty).
- PS5: `abstime` is absolute on the cond's clock; invalid `tv_nsec` or negative `tv_sec` -> EINVAL; AnyPS5 converts to a relative wait (`P/Posix/Cond.cpp:46-49`, `P/src/Cond.cpp:174-183`, `P/Posix/Common.hpp:28-46`).
- Errors: EINVAL 22, ETIMEDOUT 60, EPERM 1 (bare).
- Ariel: `pthread_cond_clockwait` with the mapped clock and the absolute time as given.
- Sources: above.

## Read/write locks (all imported by title A's `libc.prx` only)

### scePthreadRwlockInit
- Signature: `int scePthreadRwlockInit(PthreadRwlock *rwlock, const PthreadRwlockattr *attr, const char *name)` (AnyPS5 `P/include/Rwlock.hpp:11`; Kyty `Pthread.h:130`).
- PS5: allocates a rwlock object; AnyPS5 ignores `attr` and `name` (`P/src/Rwlock.cpp:81-89`); Kyty uses a host rwlock with the attr (`Pthread.cpp:1357-1389`).
- Errors: ENOMEM; EINVAL for null (Kyty).
- Ariel: allocate an Ariel rwlock `{state, writer, mutex, cond, waiting_writers}` (`state` is the urwlock word, "Reader fast path" below); store in slot. The lock counts its readers and does not know them, as AnyPS5's object (`P/include/Pthread.hpp:74-76` in 5e58891) and FreeBSD libthr's `urwlock` state. "This thread holds a read lock" is one count per thread over all rwlocks, `rdlock_count` in `struct ariel_thread` (AnyPS5 5e58891 `P/src/Rwlock.cpp:48`, a `thread_local`; FreeBSD release/11.0.0 `lib/libthr/thread/thr_rwlock.c:153-169`, `curthread->rdlock_count`). Until 2026-11-22 Ariel kept a table of 64 reader entries in each lock instead (and answered EAGAIN past 64 reading threads); no source has one.
- Sources: above.

### scePthreadRwlockDestroy
- Signature: `int scePthreadRwlockDestroy(PthreadRwlock *rwlock)` (AnyPS5 `P/include/Rwlock.hpp:12`).
- PS5: zero slot -> OK; destroyed -> EINVAL; else writes `1` and frees it if unheld (AnyPS5 `P/src/Rwlock.cpp:67-79`; Kyty `Pthread.cpp:1332-1355`).
- Ariel: as AnyPS5; EBUSY when held (FreeBSD semantics, not checked in a source).
- Sources: above.

### scePthreadRwlockRdlock / scePthreadRwlockWrlock
- Signatures: `int scePthreadRwlockRdlock(PthreadRwlock *)`, `int scePthreadRwlockWrlock(PthreadRwlock *)` (AnyPS5 `P/include/Rwlock.hpp:13,16`).
- PS5: zero slot created first; caller holding the write lock -> EDEADLK; readers wait while a writer holds **or waits**, unless the thread already holds a read lock (writer preference, recursive reads allowed); writers wait for no writer and no readers (AnyPS5 `P/src/Rwlock.cpp:44-63,91-98,121-130`; Kyty host rwlock `Pthread.cpp:1391-1421`, `1562-1592`). "Already holds a read lock" is the thread's count over **all** rwlocks, not this one's: a thread reading lock A passes a writer waiting on lock B (AnyPS5 `:44-48`; FreeBSD release/11.0.0 `thr_rwlock.c:153-169`, whose comment gives the reason: not to track every holder, at the price of letting such a thread in).
- Errors: EDEADLK 11, EINVAL; EAGAIN (Kyty; FreeBSD at `URWLOCK_MAX_READERS` readers, `thr_umtx.h:196-198`; Ariel answers it too since 2026-12-05, its count being the same 29 bits).
- Ariel: as modelled on its own object (glibc's default rwlock prefers readers, and its writer-preferring kind deadlocks recursive readers, so neither matches), with the per-thread count since 2026-11-22.
- Not settled by the sources: EDEADLK for a caller holding the write lock is AnyPS5's; FreeBSD 11.0 has no such check in `rwlock_rdlock_common` / `rwlock_wrlock_common` (`thr_rwlock.c:143-200`, `264-306`), the thread would wait. Ariel keeps AnyPS5's answer (open question 6).
- Sources: above.

### scePthreadRwlockTryrdlock / scePthreadRwlockTrywrlock
- Signatures: `(PthreadRwlock *)` (AnyPS5 `P/include/Rwlock.hpp:14,17`).
- PS5: non-blocking; EBUSY when the lock cannot be taken, also when the caller holds the write lock (AnyPS5 `P/src/Rwlock.cpp:100-106,132-138`; Kyty `Pthread.cpp:1479-1527`, implemented but not registered by NID).
- Errors: EBUSY 16, EINVAL.
- Ariel: as modelled.
- Sources: above.

### scePthreadRwlockTimedrdlock / scePthreadRwlockTimedwrlock
- Signatures: `(PthreadRwlock *, KernelUseconds usec)` (AnyPS5 `P/include/Rwlock.hpp:15,18`; Kyty `Pthread.h:132-133`).
- PS5: as Rdlock / Wrlock with a relative timeout in microseconds; a caller holding the write lock sleeps the full timeout and gets ETIMEDOUT; a timed-out writer wakes the others (AnyPS5 `P/src/Rwlock.cpp:108-119,140-155`; Kyty `Pthread.cpp:1423-1477`, not registered by NID).
- Errors: ETIMEDOUT 60, EINVAL.
- Ariel: Ariel cond wait with a monotonic deadline.
- Sources: above.

### scePthreadRwlockUnlock
- Signature: `int scePthreadRwlockUnlock(PthreadRwlock *)` (AnyPS5 `P/include/Rwlock.hpp:19`).
- PS5: releases the caller's write lock; else, when no other thread holds the write lock and the lock has readers, **one read lock, whoever took it** (the lock counts its readers and does not know them, so a thread that holds no read gives back another's and gets 0); wakes waiters when it becomes free (AnyPS5 `P/src/Rwlock.cpp:157-171`, `165-179` in 5e58891; FreeBSD release/11.0.0 `thr_rwlock.c:340-349` with `thr_umtx.h:243-268` answers the same; Kyty `Pthread.cpp:1529-1560` passes the host's answer). The caller's own read count goes down by one unless it is already 0 (AnyPS5 `:166`; FreeBSD `thr_rwlock.c:348-349` decrements it without the guard).
- Errors: EPERM 1 when another thread holds the write lock or the lock has no reader (AnyPS5 `:164-165`; FreeBSD `thr_rwlock.c:341-343`, `thr_umtx.h:254-255`); EINVAL for a destroyed slot. (This line said "neither held -> EPERM" until 2026-11-22, which no source says; Ariel answered EPERM to a caller with no read entry of its own in that lock.)
- Ariel: as modelled since 2026-11-22. A zero slot answers EPERM without creating the object (AnyPS5 creates it and answers EPERM, `:158,165`; FreeBSD answers EINVAL, `thr_rwlock.c:337-338`: open question 7).
- Tests (`test_sync`): unlock by a thread with no read while another reads -> 0 and the read is given back (control: `trywrlock` EBUSY before it); nothing held -> EPERM, from the same thread and from another; under another thread's write lock -> EPERM (control: the write lock is still held); the `pthread_rwlock_unlock` form with the bare errno (control: the sce form answers `0x80020001`); with a writer waiting, a recursive read and a read by a thread holding another rwlock get in, a thread holding none does not (control: the same thread before and after it holds the other lock).
- Sources: above; NIDs of the registered rwlock calls in Kyty `LibKernel.cpp:600-604`.

### Reader fast path (since 2026-12-05)
- Why: title E takes about 8 million read lock / unlock pairs per 5 s from 9 or more threads; each
  took the lock's mutex twice.
- Source (read for this, raw files of FreeBSD `release/11.0.0`): `sys/sys/umtx.h:59-63` (the
  state word: `URWLOCK_WRITE_OWNER` bit 31, `URWLOCK_WRITE_WAITERS` bit 30, `URWLOCK_READ_WAITERS`
  bit 29, the reader count in bits 0-28, `URWLOCK_MAX_READERS`); `lib/libthr/thread/thr_umtx.h:184-205`
  (`_thr_rwlock_tryrdlock`: count + 1 by compare-and-swap while neither the owner bit nor, unless
  the lock or the call prefers readers, the waiters bit is set; EAGAIN at the maximum), `:242-269`
  (`_thr_rwlock_unlock`: a read is count - 1 by compare-and-swap; the one that would leave 0 with
  waiters goes to the kernel, which wakes them); `thr_rwlock.c:153-169` (a thread with
  `rdlock_count` set reads with `URWLOCK_PREFER_READER`).
- Ariel: the same word in `struct ariel_rwlock`. A read lock is one compare-and-swap when no writer
  owns the lock and, the thread holding no read, none waits; a read unlock is one compare-and-swap,
  and the one that leaves the count at 0 with the waiters bit set takes the mutex and broadcasts.
  Everything else stays on the mutex and condition variable: a refused reader, every writer, every
  write unlock. The owner and waiters bits change only under the mutex. Bit 29 is not used: readers
  that wait are woken by the write unlock or a writer giving up, both under the mutex. The owner's
  id is a separate word written only by the owner (EDEADLK / EBUSY / the full timeout, and the
  unlock of its own write lock, read it without the mutex). Every answer above is unchanged.
- Interleavings (written out in `pthread_sync.c`): a writer sets the waiters bit and then reads the
  count, both on the one word, under the mutex; the last reader's decrement either comes first
  (the writer reads 0) or sees the bit (it takes the mutex, which it gets only once the writer
  sleeps, and wakes it). A reader that waits re-checks under the mutex, and the bits it waits on
  change only under the mutex with a broadcast. The owner bit is set by a compare-and-swap that
  sees count 0, a reader enters by one that sees the owner bit clear: they exclude each other.
- The wake after the last decrement touches the object after the count is 0: if that reader is
  preempted, the writer can be let in another way (a trywrlock that gets in and unlocks, its own
  timeout), the lock can be found free and destroyed, and the reader would lock freed memory.
  FreeBSD has no such window (its wake is a kernel call by address, `thr_umtx.h:268`). Ariel: the
  reader raises a `wakers` count before the compare-and-swap that may need the wake and lowers it
  after the mutex is released; destroy, once it finds the lock free, waits (yielding) for it to
  reach 0, then frees. Waiting, not EBUSY, keeps every answer of destroy as before; the wait needs
  only the mutex, which destroy no longer holds.
- Tests (`test_sync`): a writer asleep behind one read is woken by its unlock (within 1 s, its
  wait bounded at 3 s), and behind four reads that leave together, 50 rounds; 8 readers (a
  recursive read every 16th) and 2 writers for 1 s: no reader sees a writer inside, no writer a
  reader or another writer, a value only writers change is unchanged across a read section, no
  write lost, every call answers 0 within 2 s, every count back to 0. Controls (`check`):
  `RW_MUTATION=1` (readers ignore the owner bit) fails the stress test, `RW_MUTATION=2` (no wake on
  the last read unlock) fails the wake test. Two windows held open by test hooks (`RW_TEST_HOOKS`,
  test build only): the last read given back while the writer stands between setting the waiters
  bit and reading the word (it must get the lock within 1 s), control `RW_MUTATION=3` (the word
  read before the bit) fails it every run; a destroy started while the last reader stands between
  its decrement and its wake (it must wait for the wake, then answer 0), control `RW_MUTATION=4`
  (no wait) fails it every run. A timing line, not a check: about 21 ns per
  uncontended read lock + unlock pair, one thread, in the dev container.

## Thread-specific data and once

### scePthreadKeyCreate
- Signature: `int scePthreadKeyCreate(PthreadKey *key, void (*destructor)(void *))`, `PthreadKey` = `int` (AnyPS5 `core/libs/prx/libkernel/include/Api.hpp:599`, `SceTypes.hpp:205`; Kyty `Pthread.h:60,64,100`).
- PS5: takes a free slot and stores its destructor. Key numbering and capacity differ: AnyPS5 512 keys numbered from **1** (`P/src/Tsd.cpp:15,68-71,88-100`); Kyty 256 keys numbered from **0** (`Pthread.cpp:40,513-531`). Destructors run at thread exit, up to 4 rounds (AnyPS5 `P/src/Tsd.cpp:16,43-65`; Kyty `Pthread.cpp:41,551-588`).
- Errors: EAGAIN 35 when full; EINVAL for null `key` (Kyty).
- Ariel: `pthread_key_create` (glibc runs the destructors for threads Ariel starts with `pthread_create`, 4 rounds as `PTHREAD_DESTRUCTOR_ITERATIONS`), return glibc key + 1 so 0 is never a valid key; map glibc EAGAIN 11 to 35.
- Sources: above. Open question: numbering from 0 or 1 and the cap (256 or 512); FreeBSD numbers keys from 1 with `PTHREAD_KEYS_MAX` 256 (FreeBSD semantics, not checked in a source). Only matters if a title compares key values; Ariel numbers from 1 with the cap 256 (FreeBSD; open question 2, closed 2026-12-20) and logs the highest key used.

### scePthreadKeyDelete
- Signature: `int scePthreadKeyDelete(PthreadKey key)` (AnyPS5 `P/src/Tsd.cpp:102`; Kyty `Pthread.h:101`).
- PS5: frees the slot; no destructors run (AnyPS5 `P/src/Tsd.cpp:102-110`; Kyty `Pthread.cpp:534-548`).
- Errors: EINVAL for an unknown key.
- Ariel: Ariel keeps a used-bit per key (glibc does not report a bad key reliably), then `pthread_key_delete(key - 1)`.
- Sources: above.

### scePthreadSetspecific / scePthreadGetspecific
- Signatures: `int scePthreadSetspecific(PthreadKey key, void *value)`, `void *scePthreadGetspecific(PthreadKey key)` (AnyPS5 `P/src/Tsd.cpp:112,119`; Kyty `Pthread.h:102-103`).
- PS5: per-thread value; Get returns NULL for an unknown key or one never set in this thread; a value set before the key was deleted and recreated is not visible (AnyPS5 sequence numbers, `P/src/Tsd.cpp:112-126`; Kyty `Pthread.cpp:590-635`).
- Errors: Set: EINVAL for an unknown key. Get: none (NULL).
- Ariel: check the used-bit, then `pthread_setspecific` / `pthread_getspecific(key - 1)`.
- Sources: above.

### pthread_key_create / pthread_setspecific / pthread_getspecific
- Signatures: as the `sce` forms (AnyPS5 `P/Posix/Tsd.cpp:10-20`; Kyty `Pthread.h:177-180`).
- PS5: the `sce` call; create with a null `key` -> EINVAL 22; errors as bare errno; get returns the value (AnyPS5 `P/Posix/Tsd.cpp:10-20`; Kyty `Pthread.cpp:2645-2671`).
- Ariel: shared implementation.
- Sources: above; NIDs `mqULNdimTn0`, `WrOLvHU0yQM`, `0-KXaS70xy4` (Kyty `LibKernel.cpp:489-492`).

### scePthreadOnce
- Signature: `int scePthreadOnce(int32_t *once, void (*init)(void))` (AnyPS5 `core/libs/prx/libkernel/include/Api.hpp:597`; not in Kyty).
- PS5: state word 0 = never, 2 = running, 1 = done; the first caller runs `init`, others wait until it is done; if `init` is cancelled the state returns to 0 (AnyPS5 `P/src/Thread.cpp:1553-1585`). The POSIX `pthread_once_t` is `{int32 state; void *mutex}`, 16 bytes, `PTHREAD_ONCE_INIT` = `{0, NULL}` (AnyPS5 `core/libs/prx/libkernel/include/Api.hpp:47-50`, `P/Posix/Once.cpp:11-13`).
- Errors: EINVAL for null `once` or `init`.
- Ariel: compare-and-swap 0 -> 2 on the title's word, call `init`, store 1 and `FUTEX_WAKE`; waiters `FUTEX_WAIT` while it reads 2. glibc's `pthread_once` cannot be used: its state encoding differs. Cancellation reset follows once thread cancel exists.
- Sources: above.

## Open questions

1. ADAPTIVE (type 4): an error-checking spinning mutex (AnyPS5) or a plain NORMAL one (Kyty).
2. Closed 2026-12-20: keys from 1, cap 256 (FreeBSD `PTHREAD_KEYS_MAX`; the highest key in 196 run
   logs of titles A, C and H is 33; research/clean-room/pthread.md, decision 2).
3. Whether `scePthreadCondDestroy` / `scePthreadRwlockDestroy` report EBUSY with waiters or holders
   (AnyPS5 does not; Kyty passes the host's EBUSY for conds only). For rwlocks FreeBSD
   release/11.0.0 does not either (`thr_rwlock.c:95-116`: the object is freed, 0), so Ariel's
   EBUSY for a held rwlock has no source; not changed in the rwlock step of 2026-11-22.
4. The PS5 behaviour of a self-relock in `scePthreadMutexTimedlock` and the timed rwlock calls
   (AnyPS5: sleep the whole timeout, ETIMEDOUT).
5. PRIO_PROTECT is recorded and not applied on Linux; whether a title depends on it is unknown.
6. A rwlock's writer locking it again (read or write): EDEADLK (AnyPS5 `P/src/Rwlock.cpp:94,124`)
   or a wait that never ends (FreeBSD release/11.0.0, no owner check on those paths). Ariel:
   AnyPS5's.
7. `scePthreadRwlockUnlock` on a zero slot: EPERM (AnyPS5, after creating the object) or EINVAL
   (FreeBSD `thr_rwlock.c:337-338`). Ariel: EPERM, no object created.
8. The read count of a thread that unlocks with none held: kept at 0 (AnyPS5 `:166`) or taken
   below it (FreeBSD `thr_rwlock.c:348-349`, after which the thread passes waiting writers).
   Ariel: AnyPS5's. A thread whose read another thread gave back keeps its count in both sources,
   and in Ariel.
