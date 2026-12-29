# libkernel spec: time_process

Scope: the 28 time, clock, sleep, process-identity, signal-mask and process-flag entries that the
two titles import from libkernel and libScePosix (the executable, the bundled `libc.prx`, or both;
`functions.json`). Three of them (`__progname`, `__stack_chk_guard`, and the errno location returned
by `__error`) are data, not behaviour. Sources, both read-only and evidence level 3 per
`docs/PS5-ALIGNMENT.md` (emulator models, not observations of a PS5): AnyPS5 commit `6c1efc7`
(GPL-2.0-only: described, never copied) and Kyty commit `4733b7e`. AnyPS5 paths are relative to its
tree root (`core/libs/prx/...`), Kyty paths to its own (`source/emulator/...`). AnyPS5's unit tests
(`core/libs/tests/...`) are cited as statements of AnyPS5's model, not as hardware results. The
mapping column is the proposal for Ariel on Linux under `sdk/PROPOSAL-title-loader.md` (options 2A,
3A, 5A and the policy table of option 6).

## Cross-cutting facts

- **SCE error codes.** A `sceKernel*` function returns 0 on success or a negative code
  `0x80020000 | errno`, where errno is the FreeBSD number (AnyPS5
  `core/libs/prx/libkernel/KernelErrors.hpp:4-6` and the table after it; Kyty
  `source/emulator/include/Emulator/Libs/Errno.h:197-219`, e.g. `KERNEL_ERROR_EFAULT` 0x8002000E,
  `KERNEL_ERROR_EINVAL` 0x80020016). The reverse, used by the POSIX wrappers: errno = code -
  0x80020000 for codes in 0x80020001..0x80020065, else 1062 (Kyty `Errno.h:192-195`).
- **POSIX entries** (`clock_gettime`, `nanosleep`, `gettimeofday`, `getrusage`, `_sigprocmask`,
  `signal`, ...) return -1 and set the thread's errno to the FreeBSD number (Kyty
  `source/emulator/include/Emulator/Libs/Errno.h:11-21` `POSIX_CALL`; AnyPS5 writes
  `*__error()` throughout `core/libs/prx/libkernel/Time/Time.cpp`, e.g. 590-599).
- **errno numbers are FreeBSD's, not Linux's**: e.g. `EDEADLK` 11, `EAGAIN` 35, `ETIMEDOUT` 60
  (Kyty `Errno.h:77,101,128`). Linux has `EAGAIN` 11 and `EDEADLK` 35, so every Linux errno that
  reaches the title is translated by a table (1..34 mostly agree; Linux side from the Linux
  `errno.h`, not in the sources).
- **The errno cell.** `__error` (libkernel) returns the calling thread's errno address, and the
  title's own `libc.prx` imports it (functions.json), so the title's libc and Ariel's libkernel
  share one per-thread `int`. Kyty keeps it as a `thread_local int` (`src/Libs/Errno.cpp:7-12`);
  AnyPS5 returns the host's `errno` (`core/libs/prx/libc/src/Process.cpp:244-246`), which works
  only because AnyPS5 also replaces libc.
- **Type layouts** (AnyPS5 `core/libs/SceTypes.hpp:38-62`): `KernelUseconds` = `unsigned int`;
  `KernelClockid` = `int32_t`; `KernelTimespec` {int64 tv_sec, int64 tv_nsec}; `KernelTimeval`
  {int64 tv_sec, int64 tv_usec}; `KernelTimezone` {int32 tz_minuteswest, int32 tz_dsttime};
  `KernelTimesec` {int64 t, uint32 west_sec, uint32 dst_sec}. The first three match Linux x86-64
  `timespec`/`timeval`/`timezone` sizes (Linux side not in the sources), so they can be passed
  through after the clock id is translated.
- **Clock ids** are FreeBSD's (AnyPS5 `core/libs/tests/GuestFreebsdClocks.cpp:16-29`):
  0 REALTIME, 1 VIRTUAL, 2 PROF, 4 MONOTONIC, 5 UPTIME, 7 UPTIME_PRECISE, 8 UPTIME_FAST,
  9 REALTIME_PRECISE, 10 REALTIME_FAST, 11 MONOTONIC_PRECISE, 12 MONOTONIC_FAST, 13 SECOND,
  14 THREAD_CPUTIME_ID, 15 PROCESS_CPUTIME_ID. CPU-clock ids from `pthread_getcpuclockid`-style
  calls carry bit 31 (`CPU_CLOCK_BIT` 0x80000000), bit 30 for a process clock, the rest an id
  (AnyPS5 `core/libs/prx/libkernel/Pthread/include/Pthread.hpp:100-102`). Linux values differ
  (Linux `CLOCK_MONOTONIC` is 1), so the id is always translated.
- **Process start.** AnyPS5 fixes a process-start instant once, from the monotonic clock, at load
  (`Time/Time.cpp:118-123`); Kyty starts a timer subsystem at init
  (`src/Loader/Timer.cpp:15-28`). Ariel takes it in `ariel-run` before the first title code runs.
- **Fixed-value policy.** A flag the board cannot have (operation mode, Trinity mode, GPO) answers
  a constant and is logged once (proposal option 6: stubs answer the state a title already
  handles).
- **TLS constraint.** The proposal's option 3A says the loader holds no TLS of its own beyond the
  reserved block; Ariel's per-thread state here (errno cell, signal bookkeeping) must therefore live
  in that block's spare bytes below the title's part, in glibc's own TLS (shared libraries), or in
  a `pthread_key`, never in a `thread_local` of the `ariel-run` executable.

## Summary

| Function | Library | Used by | Class | Ariel on Linux (one line) |
|---|---|---|---|---|
| clock_gettime | libScePosix | A, B; exe + libc | host | translate FreeBSD clock id, Linux `clock_gettime`, errno FreeBSD |
| getpid | libScePosix | B; exe | host | Linux `getpid` |
| gettimeofday | libScePosix | A, B; exe + libc | host | Linux `clock_gettime(REALTIME)` to timeval; tz zeroed |
| __error | libkernel | A, B; exe + libc | adapt | address of Ariel's per-thread FreeBSD errno cell |
| __progname | libkernel | A, B; libc | ariel | data object: `const char*` to "eboot.bin", bound as data |
| __stack_chk_guard | libkernel | A, B; exe + libc | ariel | data object: u64, random from `getrandom` before init |
| _exit | libkernel | A, B; libc | adapt | quiesce GPU / display / audio, then Linux `_exit` |
| _nanosleep | libkernel | A, B; libc | host | same as `nanosleep` |
| _sigprocmask | libkernel | A, B; libc | adapt | translate how + 128-bit FreeBSD set, `pthread_sigmask`, keep Ariel's signals |
| getrusage | libkernel | A, B; libc | host | Linux `getrusage`, same who values, copy fields |
| nanosleep | libkernel | A, B; libc | host | Linux `nanosleep`, errno FreeBSD |
| sceKernelClockGettime | libkernel | A, B; exe + libc | host | `clock_gettime` with SCE error codes |
| sceKernelConvertLocaltimeToUtc | libkernel | A, B; libc | adapt | glibc `mktime`/`localtime_r` against the console's zone |
| sceKernelConvertUtcToLocaltime | libkernel | A, B; libc | adapt | glibc `localtime_r` (`tm_gmtoff`, `tm_isdst`) |
| sceKernelDebugRaiseException | libkernel | A, B; libc | stub | log codes and caller, return |
| sceKernelDebugRaiseExceptionOnReleaseMode | libkernel | A, B; libc | stub | log codes and caller, return |
| sceKernelGetOperationMode | libkernel | A; exe | stub | mode 2, submode 0 (AnyPS5's values) |
| sceKernelGetProcParam | libkernel | A, B; libc | ariel | base + p_vaddr of the executable's PT_SCE_PROCPARAM |
| sceKernelGetProcessTime | libkernel | A, B; exe + libc | host | microseconds of CLOCK_MONOTONIC since process start |
| sceKernelGetProcessTimeCounter | libkernel | A; exe | adapt | ticks since process start at the counter frequency |
| sceKernelGetProcessTimeCounterFrequency | libkernel | A; exe | adapt | the same value as `sceKernelGetTscFrequency` |
| sceKernelGettimeofday | libkernel | A, B; exe + libc | host | `gettimeofday` with SCE error codes |
| sceKernelIsTrinityMode | libkernel | A; exe | stub | 0 |
| sceKernelNanosleep | libkernel | A, B; exe + libc | host | Linux `clock_nanosleep`, loop on EINTR, SCE codes |
| sceKernelSetGPO | libkernel | A; exe | stub | store the bits, log changes |
| sceKernelUsleep | libkernel | A, B; exe | host | Linux sleep of n us, returns 0 |
| sceKernelUuidCreate | libkernel | A; exe | host | 16 bytes from `getrandom`, v4 version/variant bits |
| signal | libkernel | A, B; libc | adapt | translate signal number, install a trampoline via `sigaction` |

## Functions

### clock_gettime

- NID `lLMT9vJAck0`, libScePosix.
- Signature: `int clock_gettime(int clock_id, KernelTimespec *tp)` (Kyty
  `src/Libs/LibKernel.cpp:450`; AnyPS5 `core/libs/prx/libkernel/Time/Time.cpp:589`).
- PS5 model: reads the clock named by a FreeBSD id. AnyPS5: a non-CPU id outside 0..31 is EINVAL;
  ids 0, 9 realtime; 10 and 13 a coarse realtime, 13 with tv_nsec forced to 0; 4, 5, 7, 8, 11, 12
  monotonic; 1 = process user CPU time, 2 = user + system (`times`); 14 thread CPU time;
  15 process CPU time; a CPU-clock id (bit 31) reads that thread's CPU time; any other id in range
  aborts (`Time.cpp:485-587`, 468-476). Kyty: 0 realtime, 4 and 13 monotonic, anything else exits
  (`src/Kernel/Pthread.cpp:2336-2366`). **The sources disagree on id 13** (realtime seconds vs
  monotonic). FreeBSD semantics (not checked in a source): `CLOCK_SECOND` is realtime truncated
  to the second; UPTIME and MONOTONIC both count from boot.
- Errors: -1 with errno 22 (bad id) or 14 (tp null) (AnyPS5 `Time.cpp:590-599`); Kyty sets errno
  from the SCE code (`LibKernel.cpp:450-455`).
- Ariel on Linux: table id -> Linux clock: 0, 9 -> `CLOCK_REALTIME`; 10 -> `CLOCK_REALTIME_COARSE`;
  13 -> `CLOCK_REALTIME_COARSE` with tv_nsec = 0 (AnyPS5's and FreeBSD's reading); 4, 5, 7, 11 ->
  `CLOCK_MONOTONIC`; 8, 12 -> `CLOCK_MONOTONIC` (or `_COARSE`, see open question); 1, 2 ->
  `getrusage(RUSAGE_SELF)` utime / utime + stime; 14 -> `CLOCK_THREAD_CPUTIME_ID`; 15 ->
  `CLOCK_PROCESS_CPUTIME_ID`; bit 31 -> `pthread_getcpuclockid` of the matching thread. Unknown id
  -> errno 22 and a log line (no abort).
- Open: does the title use the FAST ids in a hot loop (coarse would be cheaper and FreeBSD-like)?

### getpid

- NID `HoLVWNanBBc`, libScePosix. `int getpid(void)` (AnyPS5
  `core/libs/prx/libkernel/include/Api.hpp:685`). AnyPS5 returns the host pid
  (`System/src/Process.cpp:596-605`). Kyty: not in the sources. Errors: none.
- Ariel on Linux: Linux `getpid()`.

### gettimeofday

- NID `n88vx3C5nW8`, libScePosix. `int gettimeofday(KernelTimeval *tv, KernelTimezone *tz)`
  (AnyPS5 `Time/include/Time.hpp:23`).
- PS5 model: wall time in seconds + microseconds; the timezone output, if given, is all zeros
  (AnyPS5 `Time/Time.cpp:604-628`). Kyty: not in the sources (only the sce variant).
- Errors: -1, errno 14 if either output pointer cannot be written.
- Ariel on Linux: `clock_gettime(CLOCK_REALTIME)` -> {sec, nsec / 1000}; tz written as {0, 0}.

### __error

- NID `9BcDykPmo1I`, libkernel. `int *__error(void)` (AnyPS5
  `core/libs/prx/libc/include/GuestErrno.hpp:5`; Kyty `src/Libs/LibKernel.cpp:111`).
- PS5 model: the address of the calling thread's errno (Kyty `src/Libs/Errno.cpp:7-12`, a
  `thread_local int`; AnyPS5 `core/libs/prx/libc/src/Process.cpp:244-246`, the host errno).
- Errors: none.
- Ariel on Linux: Ariel's own per-thread `int` holding FreeBSD numbers, not glibc's `errno`
  (Ariel's internal glibc calls would overwrite it with Linux numbers). Placement per the TLS
  constraint above. Every POSIX entry in Ariel writes a translated value here.
- Open: placement (spare bytes of the reserved static TLS block vs `pthread_key`); the key costs a
  call per access and `libc.prx` calls `__error` often.

### __progname

- NID `djxxOmW6-aw`, libkernel. **Data object, not a function**: a `const char *` variable.
  Kyty registers it with `LIB_OBJECT` (`src/Libs/LibKernel.cpp:640`), a pointer to a 512-byte
  buffer (`LibKernel.cpp:97-101`) filled with the executable's file name without directory
  (`src/Loader/RuntimeLinker.cpp:729`). AnyPS5: `const char*` = "eboot.bin"
  (`core/libs/prx/libkernel/System/src/Process.cpp:580`); its libc uses it for `err`/syslog
  messages (`core/libs/prx/libSceLibcInternal/Err.cpp:26`).
- Ariel on Linux: a static `const char *` pointing to "eboot.bin"; the NID table entry is marked
  data so the binder writes the variable's address into the GLOB_DAT / `R_X86_64_64` slot instead
  of a function or trap.

### __stack_chk_guard

- NID `f7uOxY9mM1U`, libkernel. **Data object, not a function**: a 64-bit canary the title's
  stack-protector code reads. Kyty: fixed `0xDeadBeef5533CCAA` (`src/Libs/LibKernel.cpp:99`, 639);
  AnyPS5: fixed `0xDEADBEEFCAFEBABE` (`core/libs/prx/libc/src/specifics/gcc/StackGuard.cpp:5`).
- Ariel on Linux: a u64 filled from `getrandom` by the loader before any title init runs, never
  changed after (a change after the first protected frame would fire `__stack_chk_fail`). FreeBSD
  semantics (not checked in a source): libc seeds the guard from kernel randomness at start.
  Marked data in the NID table, as `__progname`.

### _exit

- NID `6Z83sYWFlA8`, libkernel. `void _exit(int status)` noreturn (AnyPS5
  `core/libs/prx/libkernel/include/Api.hpp:812`).
- PS5 model: ends the process without running atexit handlers. AnyPS5 drains its host-side work
  (bounded at 8 s), flushes logs and calls `_Exit` (`System/src/Process.cpp:726-728`,
  `core/libs/prx/libc/src/Process.cpp:166-192`). Kyty maps this NID to a function calling the host
  `exit` (`src/Libs/LibKernel.cpp:323-328`, 645), which does run atexit: **the sources disagree**.
- Ariel on Linux: stop submitting, wait for the GPU queues to idle, release the display (back to
  the launcher) and audio, then Linux `_exit(status)` (exit_group). No title atexit handlers.

### _nanosleep

- NID `NhpspxdjEKU`, libkernel. Same signature as `nanosleep`; AnyPS5 forwards to it
  (`Time/Time.cpp:402-404`). Kyty: not in the sources.
- Ariel on Linux: the same function as `nanosleep`.

### _sigprocmask

- NID `6xVpy0Fdq+I`, libkernel. `int _sigprocmask(int how, const sigset *set, sigset *oset)`
  (AnyPS5 `include/Api.hpp:766`).
- PS5 model: how 1 block, 2 unblock, 3 set (AnyPS5 `System/src/Signals.cpp:64-66`); the set is
  128 bits, `uint32_t bits[4]` (AnyPS5 `core/libs/prx/libSceLibcInternal/include/Spawn.hpp:8-11`).
  AnyPS5 keeps a per-thread emulated mask and delivers pending signals on unblock
  (`Signals.cpp:594-...`, 739-746). Kyty accepts and ignores (returns 0,
  `src/Libs/LibKernel.cpp:125-134`).
- Errors: -1, errno 22 for a bad how with a set, 14 for an unreadable set (`Signals.cpp:595`, 741).
- Ariel on Linux: translate how (FreeBSD 1/2/3 -> Linux `SIG_BLOCK`/`SIG_UNBLOCK`/`SIG_SETMASK`,
  0/1/2 on Linux, not in the sources) and each set bit through the signal-number table, call
  `pthread_sigmask` (FreeBSD semantics, not checked in a source: in a threaded process the mask is
  per thread), and never let the title block Ariel's own signals (SIGSYS for the stray-syscall
  trap, the fault signals). `oset` translated back.

### getrusage

- NID `hHlZQUnlxSM`, libkernel. `int getrusage(int who, rusage *usage)` (AnyPS5
  `include/Api.hpp:721`); layout: two `KernelTimeval` then 14 `int64` fields ru_maxrss..ru_nivcsw
  (`include/Api.hpp:63-80`).
- PS5 model: who 0 = self, 1 = thread, -1 = children (answered with zeros); other who EINVAL,
  null EFAULT (AnyPS5 `System/src/Process.cpp:1074-1120`). Kyty: not in the sources.
- Ariel on Linux: Linux `getrusage` with the same who (`RUSAGE_SELF` 0, `RUSAGE_THREAD` 1,
  `RUSAGE_CHILDREN` -1 on Linux; not in the sources), fields copied one by one.

### nanosleep

- NID `yS8U2TGCe1A`, libkernel. `int nanosleep(const KernelTimespec *rqtp, KernelTimespec *rmtp)`
  (Kyty `src/Libs/LibKernel.cpp:457`; AnyPS5 `Time/Time.cpp:395`).
- PS5 model: sleeps; a cancellation point in AnyPS5 (`Time.cpp:338-...`, 384); tv_nsec outside
  0..999999999 is EINVAL, an unreadable request EFAULT, a negative tv_sec returns at once, the
  sleep is capped at INT32_MAX / 2 s (`Time.cpp:369-388`). AnyPS5 never writes rmtp; Kyty writes
  the time actually slept into rmtp and rejects a negative tv_sec (`src/Kernel/Pthread.cpp:
  2455-2483`). FreeBSD semantics (not checked in a source): EINTR on a signal with the remaining
  time in rmtp.
- Errors: -1, errno 22 / 14.
- Ariel on Linux: since 2026-11-25 (`threads-cancel.md`) the source's model: a sleep above 1 ms
  waits on the thread's own condition with a monotonic deadline so `scePthreadCancel` wakes it,
  at most 1 ms `clock_nanosleep`; no EINTR and rmtp untouched, as AnyPS5 (the FreeBSD EINTR above
  stays unmodelled).

### sceKernelClockGettime

- NID `QBi7HCK03hw`, libkernel. `int sceKernelClockGettime(KernelClockid id, KernelTimespec *tp)`
  (AnyPS5 `include/Api.hpp:803`; Kyty `include/Emulator/Kernel/Pthread.h:154`).
- PS5 model: as `clock_gettime`, with SCE codes: null tp -> 0x8002000E, other failures
  0x80020000 | errno (AnyPS5 `Time/Time.cpp:799-803`; Kyty `src/Kernel/Pthread.cpp:2336-2366`,
  the clock disagreement noted under `clock_gettime`).
- Ariel on Linux: the `clock_gettime` path, result converted to the SCE form.

### sceKernelConvertLocaltimeToUtc

- NID `0NTHN1NKONI`, libkernel. `int sceKernelConvertLocaltimeToUtc(int64_t local, int64_t
  reserved, int64_t *utc, KernelTimesec *tz, int32_t *dst_sec)` (AnyPS5 `include/Api.hpp:804`).
- PS5 model (AnyPS5 only; Kyty: not in the sources): local seconds -> UTC using the system time
  zone; `reserved` ignored; each output is optional (null skipped). `utc` = local - standard
  offset - daylight in effect, found in two passes; `tz` = {t = the input local time, west_sec =
  standard offset in seconds **east-positive despite the name**, dst_sec = daylight in effect};
  `*dst_sec` = the zone's daylight amount even when not in effect, searched within +-11 months
  (`Time/Time.cpp:755-793`, 805-822; checked by `core/libs/tests/GuestFreebsdClocks.cpp:305-322`).
- Errors: 0x8002000E for an unwritable output (`GuestFreebsdClocks.cpp:263-265`); 0 otherwise.
- Ariel on Linux: glibc `localtime_r` on a candidate, `tm_gmtoff` and `tm_isdst` give the offsets,
  same two-pass rule; the zone is the console's time-zone setting, written as `TZ` for the
  process (from the board's `/etc/localtime` until a system setting exists).
- Open: the sign of `west_sec` on a real PS5 is not in the sources (AnyPS5 stores east-positive).
- Implemented 2026-11-08 with its pair below (`system/libs/kernel_tz.c`): title A's libc.prx
  calls it (`libc.prx+0x6e7fc`, `20261108-135927-system-kms`, after its save-data mounts). The zone
  is the process's (TZ, else the board's `/etc/localtime`). An unwritable output is not detected
  (no EFAULT). `system/test_tz.c` (19 checks, POSIX TZ zones): winter and summer in both
  directions, the offsets and daylight fields, a year of round trips with exactly one miss, the
  repeated hour of the autumn change read as its first occurrence (the two-pass rule), null
  outputs, UTC; control: July expected at the winter offset must be seen as wrong.

### sceKernelConvertUtcToLocaltime

- NID `-o5uEDpN+oY`, libkernel. `int sceKernelConvertUtcToLocaltime(int64_t utc, int64_t *local,
  KernelTimesec *tz, int32_t *dst_sec)` (AnyPS5 `include/Api.hpp:805`).
- PS5 model (AnyPS5 only): local = utc + standard offset + daylight in effect; `tz` = {t = utc,
  west_sec, dst_sec} as above; `*dst_sec` = daylight in effect at that instant (not the zone's
  amount) (`Time/Time.cpp:824-839`). Null outputs skipped.
- Errors: 0x8002000E for an unwritable output (`GuestFreebsdClocks.cpp:266-268`).
- Ariel on Linux: glibc `localtime_r(utc)`; daylight = `tm_isdst ? tm_gmtoff + timezone : 0`
  (the rule AnyPS5 uses, `Time.cpp:773`).

### sceKernelDebugRaiseException

- NID `OMDRKKAZ8I4`, libkernel. `void sceKernelDebugRaiseException(int c1, int c2)` (AnyPS5
  `include/Api.hpp:675`). Both sources only log and return (AnyPS5
  `System/src/Exception.cpp:1472-1474`; Kyty `src/Libs/LibKernel.cpp:318-321`). What the PS5 does
  with it (debugger break, crash report) is not in the sources.
- Ariel on Linux: log c1, c2 and the caller as module + offset; return. A debug switch may turn it
  into `raise(SIGTRAP)`.

### sceKernelDebugRaiseExceptionOnReleaseMode

- NID `zE-wXIZjLoM`, libkernel. Same signature and same log-only behaviour (AnyPS5
  `System/src/Exception.cpp:1476-1478`; Kyty `src/Libs/LibKernel.cpp:313-316`).
- Ariel on Linux: as `sceKernelDebugRaiseException`.
- Open: the name suggests the release-mode variant really stops the title on a retail console;
  not in the sources. If a title reaches it, stopping with the codes is the safer reading.

### sceKernelGetOperationMode

- NID `NH6xARDOVv8`, libkernel. `void sceKernelGetOperationMode(int *mode, int *submode)`
  (AnyPS5 `include/Api.hpp:728`).
- PS5 model (AnyPS5 only; Kyty: not in the sources): writes mode = 2, submode = 0; null outputs
  are an error in AnyPS5 (it throws) (`System/src/Process.cpp:1278-1283`;
  `core/libs/tests/GuestOperationMode.cpp:13-15`). What the values mean is not in the sources.
- Ariel on Linux: write 2 and 0; null -> log and return.
- Open: the meaning of mode 2 / submode 0; a title that branches on it is the test.

### sceKernelGetProcParam

- NID `959qrazPIrg`, libkernel. `void *sceKernelGetProcParam(void)` (AnyPS5
  `include/Api.hpp:709`; Kyty `src/Libs/LibKernel.cpp:223`).
- PS5 model: the address of the main executable's `PT_SCE_PROCPARAM` (0x61000001) segment, i.e.
  load base + p_vaddr (Kyty `src/Loader/RuntimeLinker.cpp:579-592`, 1231-1236,
  `include/Emulator/Loader/Elf.h:57`; AnyPS5 `core/libs/prx/libc/src/ApplicationProcessParameters.cpp:
  96-117`, which also requires p_filesz >= 0x40). Fields read by AnyPS5: +0x00 u64 size (>= 0x40),
  +0x08 u32 magic 0x4942524f, +0x10 u32 PS4 SDK version, +0x14 u32 Prospero SDK version,
  +0x38 pointer to the libc parameters, whose +0x30 points to the allocator replacement table
  (`core/libs/prx/libc/src/ApplicationHeap.cpp:173-177`;
  `core/libs/prx/libkernel_sys/AdditionalExports.cpp:1700-1716`). Kyty returns 0 if there is no
  executable.
- Errors: none.
- The second instance of `libc.prx` gets a record of its own: `libc-heap-params.md`.
- Ariel on Linux: the loader records base + p_vaddr when it maps the executable and returns it;
  the pointers inside are fixed by the executable's own relocations (inference; the step-3
  relocation self-check can confirm the +0x38 slot is a RELATIVE target).

### sceKernelGetProcessTime

- NID `4J2sUJmuHZQ`, libkernel. `uint64_t sceKernelGetProcessTime(void)` (AnyPS5
  `Time/include/Time.hpp:10`; Kyty `include/Emulator/Kernel/Pthread.h:158`).
- PS5 model: microseconds since the process started, from the monotonic clock (AnyPS5
  `Time/Time.cpp:234-237`; Kyty milliseconds x 1000 of its start timer,
  `src/Kernel/Pthread.cpp:2403-2406`).
- Ariel on Linux: (`CLOCK_MONOTONIC` now - start) / 1000.

### sceKernelGetProcessTimeCounter

- NID `fgxnMeTNUtY`, libkernel. `uint64_t sceKernelGetProcessTimeCounter(void)`.
- PS5 model: a tick count since process start at the counter frequency. AnyPS5 converts monotonic
  nanoseconds since start into ticks of `sceKernelGetTscFrequency` (`Time/Time.cpp:239-243`);
  Kyty returns its start timer's raw host performance-counter ticks
  (`src/Kernel/Pthread.cpp:2408-2411`, `src/Loader/Timer.cpp:39-47`).
- Ariel on Linux: `rdtsc` - TSC at process start (Zen 2's TSC is invariant; the PS5's CPU is the
  same family), so this counter and `sceKernelReadTsc` advance together, as both sources keep them
  at one frequency.

### sceKernelGetProcessTimeCounterFrequency

- NID `BNowx2l588E`, libkernel. `uint64_t sceKernelGetProcessTimeCounterFrequency(void)`.
- PS5 model: equals the TSC frequency in AnyPS5 (`Time/Time.cpp:245-247`), which is calibrated
  once: TSC ticks against `CLOCK_MONOTONIC` over a 20 ms sleep on a pinned CPU
  (`Time.cpp:858-874`). Kyty: its timer's frequency (host performance-counter frequency,
  `src/Loader/Timer.cpp:44-47`), the same source as its `KernelGetTscFrequency`
  (`src/Kernel/Pthread.cpp:2393-2396`). The PS5's own value is not in the sources.
- Ariel on Linux: one TSC frequency for the whole process, measured at start against
  `CLOCK_MONOTONIC_RAW`, returned here and by `sceKernelGetTscFrequency`.
- Open: board test (gfx-ok) to record the measured value against the kernel's "tsc: Refined TSC
  clocksource calibration" line in `dmesg` and its spread over runs.

### sceKernelGettimeofday

- NID `ejekcaNQNq0`, libkernel. `int sceKernelGettimeofday(KernelTimeval *tp)` (AnyPS5
  `include/Api.hpp:806`; Kyty `include/Emulator/Kernel/Pthread.h:155`).
- PS5 model: wall time; null -> 0x8002000E (AnyPS5 `Time/Time.cpp:841-845`; Kyty
  `src/Kernel/Pthread.cpp:2368-2390`, which keeps only whole seconds).
- Ariel on Linux: the `gettimeofday` path with SCE codes, microseconds kept.

### sceKernelIsTrinityMode

- NID `tU5e3f9gSiU`, libkernel. `int sceKernelIsTrinityMode(void)` (AnyPS5 `include/Api.hpp:726`).
  AnyPS5 returns 0 (`System/src/Process.cpp:1270-1272`), and its PSML library treats 0 as an
  unsupported console (`core/libs/prx/libScePsml_debug/Export.cpp:163`). Kyty: not in the sources
  (it has the PS4 `KernelIsNeoMode`, `src/Libs/LibKernel.cpp:424-429`). What Trinity names is not
  in the sources.
- Ariel on Linux: 0.

### sceKernelNanosleep

- NID `QvsZxomvUHs`, libkernel. `int sceKernelNanosleep(const KernelTimespec *rqtp,
  KernelTimespec *rmtp)` (AnyPS5 `Time/include/Time.hpp:16`).
- PS5 model: as `nanosleep` but not a cancellation point and with SCE codes: bad tv_nsec
  0x80020016, null/unreadable request 0x8002000E (AnyPS5 `Time/Time.cpp:390-393`;
  `core/libs/tests/GuestNanosleep.cpp:60-63`). Kyty: `src/Kernel/Pthread.cpp:2455-2483`.
- Ariel on Linux: `clock_nanosleep(CLOCK_MONOTONIC, 0, ...)` repeated on EINTR until the whole
  time has passed; rmtp left untouched (AnyPS5) or zeroed.
- Open: whether the PS5 version returns early with EINTR is not in the sources.

### sceKernelSetGPO

- NID `ca7v6Cxulzs`, libkernel. `void sceKernelSetGPO(uint32_t bits)` (AnyPS5
  `include/Api.hpp:707`). AnyPS5 stores the bits, which `sceKernelGetGPI` then returns
  (`System/src/Process.cpp:171`, 944-950); Kyty prints them (`src/Libs/LibKernel.cpp:437-442`).
  What the outputs drive on a PS5 is not in the sources.
- Ariel on Linux: keep the value (for a later `sceKernelGetGPI`), log when it changes.

### sceKernelUsleep

- NID `1jfXLRVzisc`, libkernel. `int sceKernelUsleep(KernelUseconds us)`, us an `unsigned int`
  (AnyPS5 `Time/include/Time.hpp:15`, `core/libs/SceTypes.hpp:38`).
- PS5 model: sleeps the whole time and returns 0; AnyPS5 checks thread cancellation before and
  after (`Time/Time.cpp:357-367`); Kyty sleeps and returns 0 (`src/Kernel/Pthread.cpp:2431-...`).
- Ariel on Linux: `clock_nanosleep(CLOCK_MONOTONIC)` for us x 1000 ns, repeated on EINTR; 0.

### sceKernelUuidCreate

- NID `Xjoosiw+XPI`, libkernel. `int sceKernelUuidCreate(uint32_t *uuid)`, 4 words (AnyPS5
  `include/Api.hpp:710`).
- PS5 model: a random UUID. AnyPS5 sets the version-4 and variant bits (word 1 top nibble 4,
  word 2 low byte's top bits 10) (`System/src/Process.cpp:964-972`); Kyty four random words
  (`src/Libs/LibKernel.cpp:365-379`).
- Errors: null -> 0x80020016 (both); unwritable -> 0x8002000E (AnyPS5,
  `core/libs/tests/GuestAppInfo.cpp:122-123`).
- Ariel on Linux: 16 bytes from `getrandom`, the same version / variant bits.
- Supplied 2026-11-08 (`system/libs/kernel_process.c`): title A calls it from
  `Il2cppUserAssemblies.prx+0x297002` after about 15 minutes of play (`20261108-212001-system-kms`).
  `test_tz`: null EINVAL, the version and variant bits on two calls, the two differ.
  `run-a` headless `20261108-214303-system`.

### signal

- NID `VADc3MNQ3cM`, libkernel. `handler signal(int sig, handler h)` (AnyPS5
  `include/Api.hpp:758`).
- PS5 model (AnyPS5; Kyty: not in the sources): installs a disposition; sig outside 1..128, or a
  handler for SIGKILL (9) / SIGSTOP (17), returns -1 (`SIG_ERR`) with errno 22; SA_RESTART (0x2)
  set unless the signal is in the `siginterrupt` set; returns the previous handler
  (`System/src/Signals.cpp:34-40`, 643-655). FreeBSD numbering (9, 17) differs from Linux
  (SIGSTOP 19, SIGUSR1 10 vs FreeBSD 30, SIGBUS 7 vs 10; Linux side not in the sources).
- Ariel on Linux: translate the number, store the title's handler, install an Ariel trampoline
  with `sigaction` that calls it with the FreeBSD number; SIG_DFL / SIG_IGN pass through; Ariel's
  reserved signals (SIGSYS, the fault signals) are refused with errno 22 or chained, never
  replaced.
- Open: what the title installs (logged on first run) decides whether the trampoline must also
  build a FreeBSD `siginfo` / `ucontext` (only `sigaction` handlers see them).

### sceKernelGetGPI (title F, 2026-12-02)

- NID `4oXYe9Xmk0Q`, libkernel (shadPS4 4788f0b `aerolib.inl`). `uint64_t sceKernelGetGPI(void)`.
- Meaning: the general-purpose input bits, the counterpart of `sceKernelSetGPO`'s outputs; what
  hardware they read on a PS5 is not in the sources. shadPS4 4788f0b `kernel.cpp:230-234` answers 0
  ("stubbed on non-devkit consoles"); AnyPS5 1891347 `System/src/Process.cpp:1092-1094` answers the
  bits last given to SetGPO (0 until then), unverified on a retail console
  (`docs/dev/debt/changes/feat-libkernel-sys-get-gpi.md:7`). Not in Kyty. Nothing measured.
- Ariel: 0 while no SetGPO bit is set, the answer both sources give a retail title; after a SetGPO
  with bits the sources differ and the run stops by name.
- Title F: does not import `sceKernelSetGPO` (its import list, 2026-12-02), so it gets 0. One
  call, va 0x3edb74: the result's low byte is stored to a global (0xfe86df0), read by two
  functions (0x3edb10, 0x8bde30) that each test one bit, 0..7, chosen at run time; with 0 every
  test answers false. No other bits are read.
- Test: `test_kbatch2`, in children: 0 before any SetGPO and after SetGPO(0); after SetGPO(5) the
  named stop (exit 7). Control: an always-0 stand-in (shadPS4's), 1 fault (no stop).
