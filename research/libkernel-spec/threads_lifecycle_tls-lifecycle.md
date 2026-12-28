# libkernel spec: threads, create, join, detach, exit, names, priority, yield, open questions

Part of [threads_lifecycle_tls.md](threads_lifecycle_tls.md) (the index).

## Functions

### scePthreadCreate

- **Signature**: `int scePthreadCreate(Pthread *thread, const PthreadAttr *attr, void *(*entry)(void *), void *arg, const char *name)`.
- **PS5**: creates and starts a thread with the attribute (a null `attr` or a null handle in it
  means defaults), writes the handle to `*thread`, names it (null = empty). Affinity explicit or
  inherited; priority and policy from the attribute if explicit, else the creator's. Measured
  (AnyPS5 note): the longest name is 31 bytes, kept whole; from 32 up the answer is ENAMETOOLONG, no
  thread is made and `*thread` becomes 0; a null `thread` or `entry` crashed the console.
- **Errors**: ENAMETOOLONG; Kyty also maps host ENOMEM / EAGAIN / EDEADLK / EPERM, else EINVAL.
- **Ariel**: (1) name check; (2) the Ariel thread object, registered; (3) stack: `mmap` the
  title's size plus Ariel's margin plus a PROT_NONE guard page, `pthread_attr_setstack`; (4)
  `pthread_attr_setaffinity_np` with the PS5 mask mapped to Linux CPUs; (5) `pthread_create` with
  Ariel's start routine, which sets its key / object, copies the executable's `.tdata` and zeroes
  `.tbss` at `tp - round(memsz, align)`, sets the x87 control word 0x037f, records a return point
  for `scePthreadExit`, sets the Linux name, calls `entry(arg)`, then runs the exit work. Linux
  EAGAIN -> `0x80020023`, ENOMEM -> `0x8002000C`. Publish `*thread` before the new thread can
  observe it (AnyPS5 waits for the host thread to initialise, then releases it).
- **Sources**: AnyPS5 `Pthread/src/Thread.cpp:1126-1245`, `566-588`, `894-927`,
  `debt/libkernel.md:258-259`; Kyty `Pthread.cpp:1929-2022`.
- **Open**: Ariel's stack margin (the deepest Ariel / glibc path a title thread can enter) is to
  be measured; AnyPS5's 1 MiB default is its own host-side need, not a PS5 number.

### scePthreadDetach

- **Signature**: `int scePthreadDetach(Pthread thread)`.
- **PS5**: marks the thread detached; its resources go when it ends.
- **Errors** (measured): EINVAL for a null thread, an already detached one, or one another thread
  is joining; ESRCH for a joined or unknown one.
- **Ariel**: the checks under the thread object's lock, then `pthread_detach`.
- **Sources**: AnyPS5 `Thread.cpp:1315-1337`, `debt/libkernel.md:259`; Kyty `Pthread.cpp:2024-2038`
  (sets a flag only).

### scePthreadEqual

- **Signature**: `int scePthreadEqual(Pthread a, Pthread b)`.
- **PS5**: 1 if equal, else 0.
- **Ariel**: as modelled.
- **Sources**: AnyPS5 `Thread.cpp:1461-1463`; Kyty `Pthread.cpp:2264-2269`.

### scePthreadExit

- **Signature**: `void scePthreadExit(void *value)` (does not return).
- **PS5**: ends the calling thread with `value`: cleanup handlers, the thread dtors callback, key
  destructors, then the value is published and joiners woken. AnyPS5 then jumps back to its start
  routine instead of a host thread exit; Kyty calls the host `pthread_exit`.
- **Errors**: none.
- **Ariel**: the exit work (cleanup handlers, destructor list, key destructors, dynamic TLS freed,
  value published), then a jump (the compiler's `__builtin_longjmp`; glibc's `longjmp` would run the
  clean-up of a glibc wait it leaves) to the return point the start routine recorded, which returns
  normally from the glibc thread function. Not `pthread_exit`: glibc's forced unwind would walk
  the title's frames, whose unwind tables glibc does not know (glibc behaviour, not checked in a
  source here; a board test should confirm before relying on either). On the main thread: the
  process ends with the main-thread rules (open). Called by a title's exception handler while the
  thread is inside a wait, the exit work first takes the thread out of that wait
  (`system/libs/process.h`, "Waits").
- **Sources**: AnyPS5 `Thread.cpp:1339-1356`, `819-839`, `1112-1118`; Kyty `Pthread.cpp:2257-2262`,
  `1913-1946`.
- **Open**: what `scePthreadExit` on the main thread does on the PS5.

### scePthreadGetname

- **Signature**: `int scePthreadGetname(Pthread thread, char *name)` (`name` holds 32 bytes).
- **PS5**: copies the name, at most 31 bytes + NUL.
- **Errors**: AnyPS5: EINVAL for a null thread or `name`, ESRCH unknown; Kyty: ESRCH for a null
  thread, EFAULT for a null `name`. The sources disagree; not measured.
- **Ariel**: AnyPS5's codes (they follow its registry model).
- **Sources**: AnyPS5 `Thread.cpp:1477-1486`; Kyty `Pthread.cpp:2271-2289`.

### scePthreadGetschedparam

- **Signature**: `int scePthreadGetschedparam(Pthread thread, int *policy, KernelSchedParam *param)`.
- **PS5**: the thread's current policy and priority.
- **Errors**: EINVAL null `policy` / `param` / thread; ESRCH not live.
- **Ariel**: the recorded values.
- **Sources**: AnyPS5 `Pthread/Posix/Thread.cpp:248-253`, `Pthread/src/Thread.cpp:1488-1494`. Kyty:
  not registered.

### scePthreadJoin

- **Signature**: `int scePthreadJoin(Pthread thread, void **value)`.
- **PS5**: waits for the thread to end, stores its value if `value` is non-null.
- **Errors** (measured): EINVAL null or detached; EDEADLK joining itself; ESRCH unknown or already
  joined; EOPNOTSUPP a second concurrent join.
- **Ariel**: the checks under the object's lock, mark joining, wait (cancellation point), then
  `pthread_join` and the value; keep the object registered as joined so a stale handle answers
  ESRCH instead of reading freed memory (AnyPS5 keeps joined objects for the same reason).
- **Sources**: AnyPS5 `Thread.cpp:1247-1313`, `debt/libkernel.md:258-259`; Kyty `Pthread.cpp:2040-2073`.

### scePthreadRename

- **Signature**: `int scePthreadRename(Pthread thread, const char *name)`.
- **PS5**: replaces the name.
- **Errors**: EINVAL null thread or name; ESRCH unknown. AnyPS5's `scePthreadRename` does not check
  the length; its POSIX `pthread_rename_np` returns ENAMETOOLONG from 32 bytes
  (`docs/dev/debt/libScePosixForWebKit.md:18`). Not measured for the `sce` form.
- **Ariel**: store up to 31 bytes; ENAMETOOLONG from 32 as creation does (open); truncated copy to
  `pthread_setname_np`.
- **Sources**: AnyPS5 `Thread.cpp:1500-1511`. Kyty: not registered.

### scePthreadSelf

- **Signature**: `Pthread scePthreadSelf(void)`.
- **PS5**: the calling thread's handle. AnyPS5 makes an object on first call for a thread it did
  not create (the main thread); Kyty makes the main thread's at start (named "MainThread", Kyty's
  choice) and aborts for any other unknown thread.
- **Ariel**: the object from the thread key; `ariel-run` makes the main thread's (default
  attribute values, stack from `pthread_getattr_np`) before jumping to the entry.
- **Sources**: AnyPS5 `Thread.cpp:1358-1388`; Kyty `Pthread.cpp:255-272`, `1904-1911`.

### scePthreadSetaffinity

- **Signature**: `int scePthreadSetaffinity(Pthread thread, KernelCpumask mask)`.
- **PS5**: sets the thread's CPU mask.
- **Errors**: EINVAL null thread or mask 0; ESRCH unknown (AnyPS5); Kyty ESRCH for null.
- **Ariel**: record, map bits to Linux CPUs, `pthread_setaffinity_np`; if the mapped set is empty
  (impossible for bits 0..12 on 16 CPUs), keep the old mask.
- **Sources**: AnyPS5 `Thread.cpp:1513-1519` (records only); Kyty `Pthread.cpp:2097-2108` (stores in
  the thread's attribute only).

### scePthreadSetprio

- **Signature**: `int scePthreadSetprio(Pthread thread, int prio)`.
- **PS5** (measured, AnyPS5 note): only the low 16 bits are checked: 256..767 and 896..959 pass, and
  the value is stored as given.
- **Errors**: EINVAL for a null thread (errno untouched) and for a bad priority (and **sets errno**
  to EINVAL 22); ESRCH for a finished or joined thread.
- **Ariel**: as modelled, record only. Ariel's `errno` here is `libc.prx`'s (FreeBSD `__error()`),
  reached through the libkernel export the errno group defines.
- **Sources**: AnyPS5 `Thread.cpp:1541-1552`, `debt/libkernel.md:110`; Kyty `Pthread.cpp:2210-2250`
  (maps to Windows priorities).

### scePthreadSetschedparam

- **Signature**: `int scePthreadSetschedparam(Pthread thread, int policy, const KernelSchedParam *param)`.
- **PS5**: sets policy and priority.
- **Errors**: EINVAL for a null `param`, a policy other than 1 / 3, or a priority outside 256..767
  and 896..959; then as `scePthreadSetprio`.
- **Ariel**: record only.
- **Sources**: AnyPS5 `Pthread/Posix/Thread.cpp:39-42,255-260`. Kyty: not registered.

### scePthreadYield

- **Signature**: `void scePthreadYield(void)`.
- **PS5**: yields.
- **Ariel**: Linux `sched_yield()`.
- **Sources**: AnyPS5 `Thread.cpp:1390-1413` (Linux branch `std::this_thread::yield`); Kyty
  `Pthread.cpp:2291-2296`.

## Open questions (group)

1. How PS5 CPU numbers 0..12 pair with SMT siblings, so that Linux CPU i is the same kind of CPU
   (not in the sources; read from a title's affinity masks, e.g. which bits its job workers use).
2. Ariel's per-thread stack margin, to be measured (Ariel and glibc paths reachable from title
   threads).
3. Whether glibc's `pthread_exit` forced unwind can cross title frames (expected not; the
   `longjmp` return makes it moot, but a test should record it).
4. Where the executables' `__tls_get_addr` index gets its module word without a `DTPMOD64`
   relocation; whether `libc.prx` uses initial-exec TLS (`TPOFF64`).
5. Whether priorities ever need to be applied on Linux (nice band); deferred until a title is
   seen to starve (macro goal first).
