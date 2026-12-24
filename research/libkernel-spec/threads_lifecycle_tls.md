# libkernel spec: threads_lifecycle_tls

Scope: the 37 thread functions the two titles import (thread creation, join, detach, exit, the
thread attribute object, priority, affinity and names, yield), the thread-exit destructor hooks
the bundled `libc.prx` imports from `libSceLibcInternalExt` and libkernel, and `__tls_get_addr`,
as the title loader of `sdk/PROPOSAL-title-loader.md` will have to supply them, modelled on AnyPS5
and Kyty (evidence level 3, nothing run on a PS5 or on the board). The document is split by
subject; each part stands alone.

- [threads_lifecycle_tls-model.md](threads_lifecycle_tls-model.md): scope and sources, and the
  cross-cutting facts (error codes, handles, types, the PS5 attribute numbers, the mapping to
  Linux for threads and TLS, thread exit order).
- [threads_lifecycle_tls-summary.md](threads_lifecycle_tls-summary.md): the summary table of the
  functions (class, Ariel on Linux).
- [threads_lifecycle_tls-hooks-tls.md](threads_lifecycle_tls-hooks-tls.md): per-function entries
  for the `_sceLibcInternal*` thread-exit hooks, `pthread_create` / `join` / `self` / `equal`,
  `sched_yield`, `__pthread_cxa_finalize`, `__tls_get_addr` and the `_sceKernelRtldThreadAtexit*`
  counters.
- [threads_lifecycle_tls-attr.md](threads_lifecycle_tls-attr.md): per-function entries for the
  `scePthreadAttr*` functions.
- [threads_lifecycle_tls-lifecycle.md](threads_lifecycle_tls-lifecycle.md): per-function entries
  for `scePthreadCreate`, `Detach`, `Equal`, `Exit`, `Getname`, `Getschedparam`, `Join`, `Rename`,
  `Self`, `Setaffinity`, `Setprio`, `Setschedparam`, `Yield`, and the open questions of the group.
