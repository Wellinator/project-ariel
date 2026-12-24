# libkernel spec: threads, exit hooks, POSIX forms, TLS and rtld counters

Part of [threads_lifecycle_tls.md](threads_lifecycle_tls.md) (the index).

## Functions

### _sceLibcInternalForceTlsDestructor

- **Signature**: `int _sceLibcInternalForceTlsDestructor(KernelModule handle)` (`KernelModule` is
  `int32_t`, AnyPS5 `core/libs/SceTypes.hpp:36`); AnyPS5 notes the real return type is unknown.
- **PS5**: runs now the calling thread's registered `thread_local` destructors whose dso belongs to
  module `handle`, newest first, removing them from the list; a destructor is called only if its
  module is still loaded and the dso word points to itself; repeated up to 4 passes while a pass
  found one (the destructors may register more). Returns 0. AnyPS5's source for it is the
  disassembly of a title's `libc.prx`, function `sceLibcForceTlsDestructor(int)`
  (`docs/dev/debt/libSceLibcInternal.md:314`).
- **Errors**: none modelled.
- **Ariel**: the calling thread's destructor list in its Ariel thread object; the dso's module
  found by address in the loader's module table (the module id is the index `ariel-run` assigns,
  the same one `sceKernelGetModuleInfoFromAddr` will return). Called by `libc.prx` when a module
  is unloaded; Ariel never unloads one, so this is expected to be rare.
- **Sources**: AnyPS5 `core/libs/prx/libSceLibcInternal/Export.cpp:906-929` (pass), `1024-1030`;
  `include/Api.hpp:57`. Kyty: not in the sources.
- **Open**: the PS5 `libSceLibcInternal` export itself is not read by either source (AnyPS5
  models it from `libc.prx`'s own function).

### _sceLibcInternalThreadAtexit

- **Signature**: `int _sceLibcInternalThreadAtexit(void (*destructor)(void *), void *object, void *dsoSymbol)`.
- **PS5**: the backend of `__cxa_thread_atexit` (C++ `thread_local` destructors): registers
  (destructor, object, dso) on the calling thread's list; returns 0. AnyPS5 also installs, once,
  its list runner as libkernel's thread-dtors callback so the list runs when a thread finishes.
  FreeBSD `__cxa_thread_atexit` semantics are assumed by AnyPS5 (`docs/dev/debt/libSceLibcInternal.md:313`).
- **Errors**: none modelled (AnyPS5 throws on allocation failure).
- **Ariel**: append to the Ariel thread object's list (a thread created outside
  `scePthreadCreate` that calls it, e.g. the main thread, has an object from the start). The list
  runs at thread exit (Cross-cutting, exit order) and at `exit` through `_sceLibcInternalThreadDtors`.
- **Sources**: AnyPS5 `libSceLibcInternal/Export.cpp:863-867` (entry fields), `933-939`,
  `1014-1018`; `include/Api.hpp:26,55`. Kyty: not in the sources.
- **Open**: title A's `libc.prx` imports it from `libSceLibcInternalExt` while it also imports
  `__cxa_thread_atexit`-related libkernel hooks in title B (`_sceKernelRtldThreadAtexit*`): the two
  `libc.prx` builds use different paths; which one each calls is to be read from the module.

### _sceLibcInternalThreadDtors

- **Signature**: `void _sceLibcInternalThreadDtors(void)`.
- **PS5**: runs the calling thread's registered destructors, newest first, emptying the list.
  AnyPS5: on the main thread only this call runs them, "as `exit` does"
  (`docs/dev/debt/libSceLibcInternal.md:325`).
- **Errors**: none.
- **Ariel**: pop and call until empty (a destructor may register another).
- **Sources**: AnyPS5 `libSceLibcInternal/Export.cpp:897-903`, `1020-1022`. Kyty: not in the sources.

### pthread_create

- **Signature**: `int pthread_create(Pthread *thread, const PthreadAttr *attr, void *(*entry)(void *), void *arg)`.
- **PS5**: `scePthreadCreate` with no name; the result as a FreeBSD errno (AnyPS5); Kyty passes
  an empty name.
- **Errors**: as `scePthreadCreate`, low 16 bits (e.g. 63 for a long name cannot happen here).
- **Ariel**: call Ariel's `scePthreadCreate(thread, attr, entry, arg, NULL)`, return `code & 0xFFFF`.
- **Sources**: AnyPS5 `core/libs/prx/libkernel/Pthread/Posix/Thread.cpp:231-233`; Kyty
  `source/emulator/src/Kernel/Pthread.cpp:2574-2580`, NID registration
  `source/emulator/src/Libs/LibKernel.cpp:477` (Kyty registers it under libkernel's Posix name).

### pthread_equal

- **Signature**: `int pthread_equal(Pthread a, Pthread b)`.
- **PS5**: nonzero if the handles are equal.
- **Ariel**: `a == b`.
- **Sources**: AnyPS5 `Pthread/Posix/Thread.cpp:465-467`. Kyty: not registered.

### pthread_join

- **Signature**: `int pthread_join(Pthread thread, void **value)`.
- **PS5**: `scePthreadJoin`, FreeBSD errno.
- **Ariel**: Ariel's `scePthreadJoin`, `code & 0xFFFF`.
- **Sources**: AnyPS5 `Pthread/Posix/Thread.cpp:377-379`; Kyty `Pthread.cpp:2582-2587`,
  `LibKernel.cpp:478`.

### pthread_self

- **Signature**: `Pthread pthread_self(void)`.
- **PS5**: the same handle as `scePthreadSelf`.
- **Ariel**: `scePthreadSelf()`.
- **Sources**: AnyPS5 `Pthread/Posix/Thread.cpp:457-459`. Kyty: not registered.

### sched_yield

- **Signature**: `int sched_yield(void)`.
- **PS5**: yields the CPU; returns 0.
- **Ariel**: Linux `sched_yield()`, return 0.
- **Sources**: AnyPS5 `Pthread/Posix/Thread.cpp:477-481` (through `scePthreadYield`). Kyty: not
  registered.

### __pthread_cxa_finalize

- **Signature**: `void __pthread_cxa_finalize(void *argument)` (AnyPS5 `include/Api.hpp:598`);
  Kyty `void pthread_cxa_finalize(void *)`.
- **PS5**: called by `libc.prx`'s `__cxa_finalize`. AnyPS5 runs its own libc's exit-destructor
  list for that dso (it replaces libc, so it holds that list); Kyty does nothing. In FreeBSD libthr,
  `__pthread_cxa_finalize(struct dl_phdr_info *)` drops the `pthread_atfork` handlers whose code
  lies in the object being unloaded (FreeBSD semantics, not checked in a source).
- **Errors**: none (void).
- **Ariel**: no-op. Under option 2A `libc.prx` keeps its own `__cxa_atexit` list and runs it
  itself; Ariel never unloads a module while the title runs; if Ariel keeps atfork handlers, they
  stay valid until the process exits.
- **Sources**: AnyPS5 `Pthread/src/Thread.cpp:1592-1594`, `core/libs/prx/libc/src/RuntimeSupport.cpp:80-94`;
  Kyty `LibKernel.cpp:382-385`, `655`.
- **Open**: what the argument is on the PS5 (the sources name it only `argument` / unnamed).

### __tls_get_addr

- **Signature**: `void *__tls_get_addr(const KernelTlsIndex *index)`, index `{ uint64_t module; uint64_t offset; }`.
- **PS5**: returns the address of `offset` in the calling thread's TLS block of `module`
  (general-dynamic TLS model; FreeBSD amd64 TLS variant II per the proposal). AnyPS5 on Linux
  forwards to glibc's `__tls_get_addr` because its relinker turns each module into a real ELF
  object glibc loads; it throws on a null index or module 0. Kyty writes the module's `Program*`
  into `DTPMOD64` slots and returns that program's per-thread block, allocated on a thread's first
  use by copying the TLS image (`image_size` bytes from `image_vaddr`), plus the offset.
- **Errors**: none returned (the sources abort).
- **Ariel**: `ariel-run` maps modules itself, so glibc's resolver does not know them and Ariel
  provides its own. Module 1 (the executable): return `tp - round(memsz, align) + offset`, the
  title's part of the static block (option 3A). Module n > 1: look up the calling thread's DTV
  (an array by module id in the Ariel thread object); on a miss allocate `memsz` bytes at the
  module's `p_align`, copy `p_filesz` bytes of `.tdata`, zero the rest, store it; return block +
  offset. Freed at thread exit. Module 0 or an unknown id: name it and stop (a trap, as the
  loader's import traps).
- **Sources**: AnyPS5 `core/libs/prx/libkernel/Module/src/Tls.cpp:22-42`, `include/Api.hpp:20-23`,
  `docs/dev/debt/libkernel.md:171`; Kyty `LibKernel.cpp:46-50,214-221,666`,
  `source/emulator/src/Loader/RuntimeLinker.cpp:404-410` (DTPMOD64), `1064-1080` (lazy block),
  `519-526` (main program's thread pointer = block + image size, i.e. its end).
- **Open**: (1) title A's and B's executables import `__tls_get_addr` although their reported
  relocation counts in `tests/loader/README/steps-1-3.md` step 3 list no `DTPMOD64` (the loader prints the
  count per module: check it): if there is none, where their index's module word comes from is
  to be read from the code before the first run.
  (2) Whether `libc.prx` holds `R_X86_64_TPOFF64` (initial-exec TLS, which needs static TLS) is to
  be confirmed: the loader would count it as unsupported. (3) Kyty copies `image_size` bytes, the
  aligned `memsz`, not `filesz` + zero fill; Ariel zeroes `.tbss` (ELF TLS rule).

### _sceKernelRtldThreadAtexitDecrement

- **Signature**: AnyPS5 `int _sceKernelRtldThreadAtexitDecrement(const void *dsoSymbol)`; Kyty
  `int ...(uint64_t *)`.
- **PS5**: releases a reference `__cxa_thread_atexit` took on the module containing the address.
  Measured (AnyPS5 note): no failure was seen, neither for an address in no module nor for one
  whose Increment had been made; the module's `ref_count` stayed as it was. On the console the
  function has no result (AnyPS5 returns 0). Kyty returns 0 and does nothing.
- **Errors**: none.
- **Ariel**: return 0 (modules are never unloaded, so there is no count to keep).
- **Sources**: AnyPS5 `core/libs/prx/libkernel/System/src/Rtld.cpp:76-98,149-151`,
  `docs/dev/debt/libkernel.md:120`; Kyty `LibKernel.cpp:414-421,646`.

### _sceKernelRtldThreadAtexitIncrement

- **Signature**: as Decrement.
- **PS5**: takes a reference on the module containing `dsoSymbol` while it has `thread_local`
  destructors. Measured (AnyPS5 note): 0 when a module holds the address, -1 when none does (tried
  with null, the stack and the heap); `libc.prx`'s `__cxa_thread_atexit` fails when it returns
  nonzero. Kyty returns 0 always.
- **Errors**: -1 (not an SCE code).
- **Ariel**: 0 if the address lies inside a loaded module's mapped range (loader table), else -1.
- **Sources**: AnyPS5 `Rtld.cpp:67-74,153-155`, `docs/dev/debt/libkernel.md:120`; Kyty
  `LibKernel.cpp:405-412,665`.
