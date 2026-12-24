# libkernel spec: threads, scope and cross-cutting facts

Part of [threads_lifecycle_tls.md](threads_lifecycle_tls.md) (the index).

Scope: the 37 thread functions the two titles import (thread creation, join, detach, exit, the
thread attribute object, priority, affinity and names, yield), the thread-exit destructor hooks the
bundled `libc.prx` imports from `libSceLibcInternalExt` and libkernel, and `__tls_get_addr`, as the
title loader of `sdk/PROPOSAL-title-loader.md` (option 5A, the NID table; option 3A, the title's
TLS) will have to supply them. Sources, both read only and both evidence level 3 per
`docs/PS5-ALIGNMENT.md`: AnyPS5 commit `6c1efc7` (GPL-2.0-only; read as a reference, no code copied)
and Kyty commit `4733b7e`. Paths are relative to each tree's root. AnyPS5's `docs/dev/debt/*.md`
include some PS5 measurements (firmware 13.60, from a payload); those are marked "measured (AnyPS5
note)" and are still level 3 for this project (not run by us). Nothing here was run on a PS5 or on
the board. Kyty is a PS4 emulator for most of this surface: where its numbers are PS4 numbers, that
is said.

## Cross-cutting facts

- **Error codes.** An `sce*` function returns 0 (`SCE_OK`) or `0x80020000 | errno`, the errno in
  **FreeBSD** numbering (AnyPS5 `core/libs/prx/libkernel/KernelErrors.hpp:4-6`; Kyty
  `source/emulator/include/Emulator/Libs/Errno.h:197-284`, literal constants). The ones this group
  returns: EPERM `0x80020001`, ESRCH `0x80020003`, EDEADLK `0x8002000B` (11), ENOMEM `0x8002000C`,
  EFAULT `0x8002000E`, EINVAL `0x80020016`, EAGAIN `0x80020023` (35), ENOTSUP / EOPNOTSUPP
  `0x8002002D` (45), ETIMEDOUT `0x8002003C`, ENAMETOOLONG `0x8002003F` (63) (AnyPS5
  `KernelErrors.hpp:18,52,70,106`; Kyty `Errno.h:208,219,262`). The code is the return value;
  `errno` is not set, with one exception below (`scePthreadSetprio`).
- **POSIX forms** (`pthread_create`, `pthread_join`, ... from `libScePosix`) return the plain
  FreeBSD errno: the low 16 bits of the `sce` code, 0 for success (AnyPS5
  `core/libs/prx/libkernel/Pthread/Posix/Common.hpp:19-21`, used by every wrapper; Kyty
  `Errno.h:37-45` `POSIX_PTHREAD_CALL` through `KernelToPosix`). Linux errno numbers differ from
  FreeBSD's (EAGAIN is 11 on Linux, EDEADLK 35), so Ariel never passes a Linux errno through: each
  case maps to the FreeBSD value.
- **Handles.** `Pthread` and `PthreadAttr` are 8-byte opaque pointers to library-private objects:
  AnyPS5 `using Pthread = PthreadPrivate*`, `using PthreadAttr = PthreadAttrPrivate*`
  (`core/libs/SceTypes.hpp:195,197`); Kyty the same shape (`source/emulator/src/Kernel/Pthread.cpp`,
  `PthreadAttrInit` stores `new PthreadAttrPrivate` into `*attr`, line 892). The title owns only the
  8-byte slot; `scePthreadAttrInit` writes a new object's address into it, `Destroy` frees it and
  clears the slot (AnyPS5 `Pthread/src/Attr.cpp:53-75`). Ariel chooses the object layout freely.
  AnyPS5 validates thread handles against a registry of live threads and answers ESRCH for an
  unknown one (`Pthread/src/Thread.cpp:1250-1252`); Ariel should do the same.
- **Other types.** `KernelCpumask` is `uint64_t` (AnyPS5 `SceTypes.hpp:37`); `KernelSchedParam`
  is `{ int sched_priority; }` (`SceTypes.hpp:73-75`); the entry is
  `void *(*)(void *)` SysV (`SceTypes.hpp:196`); the TLS index is `{ uint64_t module; uint64_t
  offset; }` (AnyPS5 `core/libs/prx/libkernel/include/Api.hpp:20-23`). Every function here uses
  the SysV x86-64 ABI (AnyPS5 `APS5_VABI`, Kyty `KYTY_SYSV_ABI`), Linux's own: no thunk.
- **PS5 thread attributes (the numbers).**

  | Attribute | PS5 values (as the sources model them) | Source |
  |---|---|---|
  | Priority | 256 (highest) .. 767 (lowest) for attributes and `sched_get_priority_min/max`; `scePthreadSetprio` also accepts 896 .. 959 (low 16 bits checked); default **700** | AnyPS5 `Pthread/src/Attr.cpp:88-89,59`, `Pthread/src/Thread.cpp:1545-1549`, `System/src/Process.cpp:993-1007`, `Pthread/include/Pthread.hpp:99`; Kyty `Pthread.cpp:899-900` (700) |
  | Policy | 1 (`SCHED_FIFO`, the default) or 3 (`SCHED_RR`); anything else ENOTSUP | AnyPS5 `Attr.cpp:16,60,218-225`, `Pthread/Posix/Thread.cpp:32-33` |
  | Inherit sched | 0 explicit, 4 inherit (default 4) | AnyPS5 `Attr.cpp:61,208-216`, `Pthread.hpp:103-104`; Kyty `Pthread.cpp:1198-1214` |
  | Detach state | 0 joinable (default), 1 detached | AnyPS5 `Attr.cpp:14-15,77-83`; Kyty `Pthread.cpp:1155-1170` |
  | Affinity | bit i = CPU i; available mask **0x1FFF** (13 CPUs) is the default and `sceKernelGetAvailableCpumask`; any mask accepted by the attribute setter. Kyty's default 0x7f is the PS4's 7 | AnyPS5 `Pthread.hpp:98,123`, `Thread.cpp:1465-1467`, `docs/dev/debt/libc.md:142` (measured: available mask 0x1fff, `hw.ncpu` 16); Kyty `Pthread.cpp:896` |
  | Stack size | minimum 16384; default **64 KiB on the console** (measured, AnyPS5 note), 1 MiB in AnyPS5 because its host code runs on title threads | AnyPS5 `Attr.cpp:12-13,99-109`, `docs/dev/debt/libkernel.md:107` |
  | Guard size | 0x1000 | AnyPS5 `Pthread.hpp:125`; Kyty `Pthread.cpp:897` |
  | Name | at most 31 bytes + NUL; 32 or more fails creation with ENAMETOOLONG | AnyPS5 `Thread.cpp:60,1128-1131`, `docs/dev/debt/libkernel.md:259` (measured) |
  | x87 control word | a new thread starts with 0x037f | AnyPS5 `Thread.cpp:66,902` |

- **Mapping to Linux, the thread itself.** Every PS5 thread is a glibc `pthread_create` thread
  with an Ariel thread object (handle, name, PS5 priority / policy / inherit / affinity, stack,
  return value, join state, per-thread destructor list, per-module TLS blocks). **Priority and
  policy are kept and answered back to the title, but Linux is not told of them** in the first
  course, as in AnyPS5 (`docs/dev/debt/libkernel.md:110`): Linux `SCHED_FIFO` / `SCHED_RR` need
  `CAP_SYS_NICE` or an `RLIMIT_RTPRIO`, and the policy numbers differ (FreeBSD RR 3, Linux RR 2), so
  nothing is passed through. A nice-value band is a later, measured step if a title starves.
  **Affinity is applied**: the BC-250 has 16 logical CPUs (`docs/BOARD-FACTS/machine-and-clock.md`,
  CPU row), so PS5 bit i maps to Linux CPU i (bits 0..12 all exist), through
  `pthread_attr_setaffinity_np` at creation and `pthread_setaffinity_np` later, the mask ANDed with
  the online set. Whether PS5 CPU numbers pair SMT siblings the way Linux numbers the Zen 2 threads
  is not in the sources (open question below). **Names**: Ariel keeps the full 31-byte PS5 name;
  Linux `pthread_setname_np` takes 15 bytes + NUL (Linux `TASK_COMM_LEN` 16; not checked in a source
  here), so the Linux name is a truncated copy for debugging only.
- **Mapping to Linux, the title's TLS (option 3A, `tests/loader/README/steps-1-3.md` step 2).** In variant II the
  executable's block is the top of `ariel-run`'s single static TLS block: the title's code reaches
  it at `tp - round(memsz, align)`. Every thread Ariel starts (and the main thread before the
  entry point) copies the executable's `.tdata` (`p_filesz` bytes) there and zeroes the rest up
  to `memsz`, before any title code runs. Modules (`libc.prx`, TLS 0x468 bytes) get dynamic TLS
  through Ariel's `__tls_get_addr`: `ariel-run` writes its own module id into `DTPMOD64` slots
  (1 = the executable, n + 1 for the n-th module; `system/loader/module.c:265-267`,
  `system/loader/ariel_run.c:73,95`) and the symbol offset plus addend into `DTPOFF64`
  (`module.c:268-269`). Ariel's own per-thread state cannot be `__thread` data (step 2's
  consequence: the loader holds no other TLS); it is reached through a glibc `pthread_key_t`
  (`pthread_getspecific`, no ELF TLS), or, as a faster variant if measured hot, through the bytes
  of `ariel-run`'s block below the title's part (`[tp - B, tp - round(S, align))`).
- **Thread exit order** (both sources agree on the shape): the thread's C++ `thread_local`
  destructors registered through libc (the "thread dtors" callback), then pthread key destructors,
  then the return value is published and joiners are woken (AnyPS5 `Thread.cpp:819-839`; Kyty
  `Pthread.cpp:1913-1927`, the callback from `KernelSetThreadDtors`, line 2418). Ariel adds: free
  the thread's dynamic TLS blocks (Kyty frees them at join, `Pthread.cpp:2062`).
