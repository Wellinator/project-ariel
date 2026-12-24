# libkernel spec: threads, summary table

Part of [threads_lifecycle_tls.md](threads_lifecycle_tls.md) (the index).

## Summary

| Function | Library | Used by | Class | Ariel on Linux (one line) |
|---|---|---|---|---|
| _sceLibcInternalForceTlsDestructor | libSceLibcInternalExt | A libc.prx | adapt | Run, newest first, the calling thread's registered destructors whose dso lies in module `handle`; up to 4 passes; return 0 |
| _sceLibcInternalThreadAtexit | libSceLibcInternalExt | A libc.prx | adapt | Append (destructor, object, dso) to the calling thread's list; return 0 |
| _sceLibcInternalThreadDtors | libSceLibcInternalExt | A libc.prx | adapt | Pop and call the calling thread's list, newest first |
| pthread_create | libScePosix | A exe | adapt | `scePthreadCreate(..., name = NULL)`, code converted to FreeBSD errno |
| pthread_equal | libScePosix | A exe | adapt | Handle comparison, nonzero if equal |
| pthread_join | libScePosix | A exe | adapt | `scePthreadJoin`, FreeBSD errno |
| pthread_self | libScePosix | A exe | adapt | `scePthreadSelf` |
| pthread_detach | libScePosix | A Il2cppUserAssemblies.prx | adapt | `scePthreadDetach`, bare errno |
| pthread_attr_init | libScePosix | A Il2cppUserAssemblies.prx | adapt | `scePthreadAttrInit`, bare errno (AnyPS5 `P/Posix/Attr.cpp:98-101`) |
| pthread_attr_destroy | libScePosix | A Il2cppUserAssemblies.prx | adapt | `scePthreadAttrDestroy`, bare errno (`P/Posix/Attr.cpp:17-20`) |
| pthread_attr_setstacksize | libScePosix | A Il2cppUserAssemblies.prx | adapt | `scePthreadAttrSetstacksize`, bare errno (`P/Posix/Attr.cpp:144-147`) |
| sched_yield | libScePosix | A exe | host | Linux `sched_yield()`, return 0 |
| __pthread_cxa_finalize | libkernel | A, B libc.prx | stub | No-op: Ariel never unloads a module while the title runs |
| __tls_get_addr | libkernel | A, B exe + libc.prx | ariel | Module 1: the executable's block at `tp - round(memsz, align)`; others: the thread's lazily allocated per-module block, + offset |
| _sceKernelRtldThreadAtexitDecrement | libkernel | B libc.prx | ariel | Return 0 |
| _sceKernelRtldThreadAtexitIncrement | libkernel | B libc.prx | ariel | 0 if the address lies in a loaded module (loader table), else -1 |
| scePthreadAttrDestroy | libkernel | A, B exe + libc.prx | adapt | Free the attribute object, clear the slot |
| scePthreadAttrGet | libkernel | A, B libc.prx | adapt | Fill an attribute from a live thread's recorded state and its real stack |
| scePthreadAttrGetaffinity | libkernel | A, B libc.prx | adapt | Return the attribute's mask |
| scePthreadAttrGetdetachstate | libkernel | A, B libc.prx | adapt | Return 0 / 1 |
| scePthreadAttrGetschedparam | libkernel | A, B exe + libc.prx | adapt | Return the recorded PS5 priority |
| scePthreadAttrGetstackaddr | libkernel | A Il2cppUserAssemblies.prx | adapt | The attribute's stack address (lowest byte; NULL until `scePthreadAttrGet`); null output EINVAL (AnyPS5 `P/src/Attr.cpp:182-186`; Kyty `Pthread.cpp:1105`) |
| scePthreadAttrGetstacksize | libkernel | A Il2cppUserAssemblies.prx | adapt | The attribute's stack size (`P/src/Attr.cpp:188-192`) |
| scePthreadAttrGetstack | libkernel | (none yet) | adapt | Both, one call (`P/src/Attr.cpp:111-116`) |
| scePthreadAttrGetguardsize | libkernel | (none yet) | adapt | The guard size, 0x1000 by default (`P/src/Attr.cpp:149-153`) |
| scePthreadAttrInit | libkernel | A, B exe + libc.prx | adapt | New attribute: 64 KiB stack, joinable, priority 700, policy 1, inherit 4, mask 0x1FFF |
| scePthreadAttrSetaffinity | libkernel | A exe | adapt | Store any mask, mark it explicit |
| scePthreadAttrSetdetachstate | libkernel | A exe | adapt | 0 or 1, else EINVAL |
| scePthreadAttrSetinheritsched | libkernel | A, B exe + libc.prx | adapt | 0 or 4, else ENOTSUP |
| scePthreadAttrSetschedparam | libkernel | A, B exe + libc.prx | adapt | 256..767, else ENOTSUP; recorded only |
| scePthreadAttrSetschedpolicy | libkernel | A exe | adapt | 1 or 3, else ENOTSUP; recorded only |
| scePthreadAttrSetstacksize | libkernel | A, B exe + libc.prx | adapt | >= 16384, else EINVAL |
| scePthreadCreate | libkernel | A, B exe + libc.prx | adapt | glibc thread on an Ariel-mapped stack, affinity applied, title TLS initialised, then the entry |
| scePthreadDetach | libkernel | A, B exe + libc.prx | adapt | PS5 join-state checks, then `pthread_detach` |
| scePthreadEqual | libkernel | A, B libc.prx | adapt | 1 if the handles are equal, else 0 |
| scePthreadExit | libkernel | A, B exe + libc.prx | adapt | Exit work, then jump back to Ariel's start routine (no forced unwind through title frames) |
| scePthreadGetname | libkernel | B libc.prx | adapt | Copy up to 31 bytes + NUL |
| scePthreadGetschedparam | libkernel | A exe | adapt | Recorded policy and priority |
| scePthreadGetthreadid | libkernel | A libSceJobManager.prx | ariel | The thread object's id: FreeBSD's lwp id range (NO_PID = 100000, `sys/sys/proc.h:975-977`, `kern_thread.c:256`), main = 100001, counting up, never reused (AnyPS5 `P/src/Thread.cpp:1496-1498`) |
| scePthreadJoin | libkernel | A, B exe + libc.prx | adapt | PS5 join-state checks, wait, `pthread_join`, return value |
| scePthreadRename | libkernel | A exe | adapt | Store the name; truncated copy to `pthread_setname_np` |
| scePthreadSelf | libkernel | A, B exe + libc.prx | adapt | The calling thread's Ariel object (main thread's made before the entry) |
| scePthreadSetaffinity | libkernel | A exe | adapt | Mask 0 EINVAL; record and `pthread_setaffinity_np` |
| scePthreadSetprio | libkernel | A exe | adapt | Range check (low 16 bits 256..767 or 896..959), record only |
| scePthreadSetschedparam | libkernel | A exe | adapt | Policy 1/3 and priority range, record only |
| scePthreadYield | libkernel | A, B exe + libc.prx | host | `sched_yield()` |

Classes: host 2, adapt 39, ariel 4, stub 1, unknown 0.
