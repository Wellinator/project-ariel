# Part III: libkernel specification (index, 2026-11-07)

What this is: the specification of every system function that the two reference titles (A and B)
import from libkernel and its companion libraries, written so that Ariel can implement them on
Linux behind the NID table of `sdk/PROPOSAL-title-loader.md` (option 5A). This page is the index;
the specification itself is the eight group files in `research/libkernel-spec/`, and the function
list is `research/libkernel-spec/functions.json`.

## Scope

- **Titles:** A and B (identifiers only in `private/`).
- **Importers:** each title's executable and the `libc.prx` it ships with (loaded like the
  executable, option 2A). 106 functions are imported only by an executable, 72 only by a
  `libc.prx`, 51 by both.
- **Functions:** 229 in total, from four libraries: `libkernel` 171, `libScePosix` 48,
  `libSceLibcInternalExt` 6, `libSceSysmodule` 4. 123 are used by both titles, 89 by A only,
  17 by B only.
- **Unnamed NIDs:** 12 of the 229 had no name in `functions.json`; all 12 are named below.

## Sources

| Source | Commit | Licence and use | Evidence level |
|---|---|---|---|
| AnyPS5 | `6c1efc7` | GPL-2.0-only; read as a reference, no code copied | 3 (`docs/PS5-ALIGNMENT.md`) |
| Kyty | `4733b7e` | read as a reference, no code copied; a PS4 emulator, so its numbers are PS4 numbers where they differ | 3 |

Nothing in the specification was run on a PS5 or on the board: every behaviour is how the two
emulators model it. A few AnyPS5 notes (`docs/dev/debt/*.md`) record values its authors measured
on a PS5; the group files mark those "measured (AnyPS5 note)", still level 3 for this project.
Linux-side facts (Linux errno numbers, clock ids, flag bits) are not in either source and are
labelled so where they appear.

## Groups

Classes, as the group files use them: **host** = a thin Linux / glibc call with arguments and
errno translated; **adapt** = PS5 semantics kept in an Ariel object over a Linux primitive;
**ariel** = Ariel's own state with no Linux counterpart (loader, module table, direct memory and
GPU VA); **stub** = a fixed answer, logged once; **unknown** = behaviour not established.

| Group | File | Functions | host | adapt | ariel | stub | unknown |
|---|---|---:|---:|---:|---:|---:|---:|
| Modules, loader hooks, sysmodule, the 12 unnamed NIDs | `libkernel-spec/modules.md` | 24 | 1 | 8 | 11 | 4 | 0 |
| Memory (direct, flexible, virtual ranges, sanitizer hooks) | `libkernel-spec/memory.md` | 21 | 1 | 7 | 10 | 3 | 0 |
| Threads: lifecycle, attributes, TLS, thread-exit hooks | `libkernel-spec/threads_lifecycle_tls.md` | 37 | 2 | 31 | 3 | 1 | 0 |
| Threads: mutexes, conds, rwlocks, keys, once | `libkernel-spec/threads_sync_objects.md` | 46 | 7 | 39 | 0 | 0 | 0 |
| Sync (event queues, event flags, semaphores, wait on address) | `libkernel-spec/sync.md` | 20 | 0 | 20 | 0 | 0 | 0 |
| Time, process identity, signals, process flags | `libkernel-spec/time_process.md` | 28 | 12 | 8 | 3 | 5 | 0 |
| Files (POSIX and `sceKernel*` I/O, directories, APR reads) | `libkernel-spec/files.md` | 38 | 33 | 4 | 0 | 1 | 0 |
| Network (BSD sockets) | `libkernel-spec/network.md` | 15 | 8 | 7 | 0 | 0 | 0 |
| **Total** | | **229** | **64** | **124** | **27** | **14** | **0** |

Counts are taken from each file's Summary table. For `modules.md` the table gives ariel 11 /
stub 4 (the group agent's report said 10 / 5; the table is what the file specifies).

Coverage was checked mechanically: every function of `functions.json` (by name, or by NID for the
unnamed ones) has a `### ` section in exactly one group file; some sections cover a POSIX name and
its `scePthread*` twin together (`threads_sync_objects.md`).

## NIDs named during this work

All twelve were named by hashing identifiers from both trees with the NID function (SHA-1 of the
name followed by a fixed 16-byte suffix, first 8 bytes reversed, base64 with `+` / `-`; AnyPS5
`tools/nid_names.py:19-20`, `:32-34`), and each hash was recomputed for this index. Details and
the line where each identifier occurs: `libkernel-spec/modules.md`.

| NID | Name | Where the identifier occurs |
|---|---|---|
| `NWtTN10cJzE` | `sceLibcHeapGetTraceInfo` | Kyty `source/emulator/src/Libs/LibC.cpp:151` (literal); AnyPS5 `core/libs/prx/libSceLibcInternal/Export.cpp:1010` |
| `6BpEZuDT7YI` | `pthread_key_delete` | Kyty `source/emulator/src/Libs/LibKernel.cpp:490` (literal); AnyPS5 `core/libs/prx/libkernel/include/Api.hpp:548` |
| `RXXqi4CtF8w` | `pthread_cond_destroy` | AnyPS5 `Api.hpp:427` (not registered in Kyty) |
| `EgmLo6EWgso` | `pthread_rwlock_unlock` | AnyPS5 `Api.hpp:480` |
| `Ou3iL1abvng` | `__stack_chk_fail` | Kyty `LibKernel.cpp:659` (literal); AnyPS5 `core/libs/prx/libc/src/Process.cpp:248` |
| `WhCc1w3EhSI` | `_sceKernelSetThreadAtexitReport` | Kyty `LibKernel.cpp:667` (literal); AnyPS5 `Api.hpp:749` |
| `crb5j7mkk1c` | `_is_signal_return` | AnyPS5 `Api.hpp:777` |
| `iGjsr1WAtI0` | `pthread_rwlock_rdlock` | AnyPS5 `Api.hpp:473` |
| `p5EcQeEeJAE` | `_sceKernelRtldSetApplicationHeapAPI` | Kyty `LibKernel.cpp:660` (literal); AnyPS5 `Api.hpp:745` |
| `pB-yGZ2nQ9o` | `_sceKernelSetThreadAtexitCount` | Kyty `LibKernel.cpp:661` (literal); AnyPS5 `Api.hpp:748` |
| `rNhWz+lvOMU` | `_sceKernelSetThreadDtors` | Kyty `LibKernel.cpp:664` (literal); AnyPS5 `Api.hpp:750` |
| `sIlRvQqsN2Y` | `pthread_rwlock_wrlock` | AnyPS5 `Api.hpp:481` |

All twelve are in `system/libs/nid_names.tsv`, each hash recomputed.

## Cross-cutting conventions

One line each; the file named holds the detail and the citations.

- **SCE error form:** `sceKernel*` / `scePthread*` return 0 or `0x80020000 | errno`, errno in FreeBSD numbering, never setting errno (`sync.md`, `files-model.md`).
- **Other facilities:** `libSceSysmodule` errors are `0x805A1000` / `0x805A1001` (`modules.md`); `libSceNet` uses `0x80410100 + errno`, for contrast only (`network.md`).
- **POSIX `pthread_*` names** return the bare FreeBSD errno (low 16 bits of the SCE code) and do not set errno (`threads_sync_objects.md`).
- **Syscall-style POSIX names** (`open`, `read`, `socket`, `clock_gettime`, ...) return -1 and set errno (`files-model.md`, `network.md`, `time_process.md`).
- **errno translation:** one Ariel table from Linux errno **symbols** to FreeBSD numbers, shared by all groups; unmapped values log once and become EIO (`files-model.md`; socket errnos in `network.md`).
- **errno cell:** `__error` returns an Ariel per-thread `int` that only ever holds FreeBSD values, not glibc's `errno` (`time_process.md`, `files-model.md`).
- **Ariel per-thread state and TLS:** no `thread_local` in `ariel-run` (option 3A); spare bytes of the reserved static block, glibc TLS of a shared library, or a `pthread_key` (`time_process.md`).
- **ABI:** every export is SysV x86-64, Linux's own, so no thunk (`memory.md`, `threads_lifecycle_tls-model.md`).
- **Handles:** 8-byte opaque values (pointers to library objects, or a counter for event queues); Ariel chooses the layout and validates every handle against a registry (`threads_lifecycle_tls-model.md`, `threads_sync_objects.md`, `sync.md`).
- **Static initializers:** a zero mutex / cond / rwlock slot is created on first use; AnyPS5 sentinels `1` (adaptive initializer / destroyed) and `2` (destroyed mutex) (`threads_sync_objects.md`).
- **Timeouts:** `sce` waits take a relative `KernelUseconds` pointer (null = forever, in/out time left) on a monotonic clock; POSIX timed calls take an absolute `KernelTimespec` on the realtime clock (`sync.md`, `threads_sync_objects.md`).
- **Clock ids** are FreeBSD's (0 realtime, 4 monotonic, ...; CPU clocks carry bit 31) and are always translated (`time_process.md`).
- **Types:** `KernelTimespec` / `KernelTimeval` / `KernelTimezone` / `KernelTimesec` layouts (`time_process.md`); `ModuleInfoEx` 0x1A8 bytes and `ModuleInfoForUnwind` (`modules.md`).
- **Memory grain:** the PS5 page is 16 KiB; lengths, offsets and alignments are checked against it by Ariel (`memory.md`).
- **Protection and map flags:** prot mask 0x3F7 (CPU 1/2/4, GPU 0x10/0x20), map flags 0x10 fixed, 0x80 no-overwrite, 0x400000 no-coalesce (`memory.md`).
- **Address arena:** first fit upward from 0x200000000 below 0xFC00000000, hole at [0x7FFFFC000, 0x1000000000) (`memory.md`).
- **GPU visibility:** any mapping whose prot has GPU bits is GPU-visible at the same address, flexible memory included (`memory.md`).
- **Thread attribute numbers:** priority 256..767 (default 700), policy FIFO 1 / RR 3, inherit 4, affinity mask 0x1FFF, stack minimum 16 KiB, guard 0x1000, name under 32 bytes (`threads_lifecycle_tls-model.md`).
- **Paths:** `/app0` is the dump's folder, read-only; other mounts answer ENOENT until their library mounts them; lookups with `openat` on mount roots (`files-model.md`).
- **Open flags** are FreeBSD's (`O_CREAT 0x200`, `O_DIRECTORY 0x20000`, `O_CLOEXEC 0x100000`, ...), translated by name (`files-model.md`).
- **sockaddr** has FreeBSD's length byte (`sa_len`) and a one-byte family; `AF_INET6` is 28 (`network.md`).
- **NID of a name:** the hash above, used by `sceKernelDlsym` and the NID table (`modules.md`).
- **Fixed-value policy:** a flag the board cannot have (operation mode, Trinity mode, GPO) answers a constant and logs once (`time_process.md`).

## Open questions worth deciding before implementation

Each needs a decision (or a board test) before the function it blocks is written; the group file
has the context.

1. **Direct memory size** reported by `sceKernelGetDirectMemorySize`: AnyPS5's 13824 MiB cannot all
   be backed on the 16 GB board; report what VRAM + GTT can give, or the PS5 figure and fail late
   (`memory.md`; needs a board measurement).
2. **`memory_type` to amdgpu domain** (VRAM or GTT, flags), and whether the BO is created at
   allocation or lazily (`memory.md`; the sources name no type values).
3. **Flexible memory with GPU bits:** the proposal assumed flexible memory is CPU only; both sources
   make it GPU-visible (userptr BO at the same address). Confirm the change of assumption
   (`memory.md`).
4. **errno cell placement:** spare bytes of the reserved static TLS block or a `pthread_key`
   (`time_process.md`; `libc.prx` calls `__error` often). **Implemented 2026-11-07 as the
   spare bytes**: `struct ariel_thread`, the bottom 256 bytes of the block (`system/libs/process.h`),
   no call per access; the title's TLS may use 64 KiB - 256. Open to the author's review.
5. **`__tls_get_addr` for the executables:** where the index's module word comes from when no
   `DTPMOD64` relocation is reported; whether `libc.prx` uses initial-exec TLS
   (`threads_lifecycle_tls-lifecycle.md`; the loader's relocation counts answer it).
6. **Application heap API** handed over by `_sceKernelRtldSetApplicationHeapAPI`: meaning of the
   table entries, its size (64 or 65), and whether dynamic TLS blocks must come from it
   (`modules.md`).
7. **APR command encoding:** AnyPS5's non-Nop commands are its own form, not the console's; decide
   whether Ariel's libSceAmpr and APR executor may share an Ariel encoding (first run: log who
   writes the buffers) (`files-apr.md`).
8. **Writes under `/app0`:** the PS5's error code is not in the sources; EROFS `0x8002001E` is
   proposed (`files-model.md`).
9. **ADAPTIVE mutex (type 4)** as error-checking spinning (AnyPS5) or NORMAL (Kyty); TSD keys from
   0 or 1, cap 256 or 512 (`threads_sync_objects.md`).
10. **PS5 CPU numbering vs SMT siblings** for affinity masks, and Ariel's per-thread stack margin
    (`threads_lifecycle_tls-lifecycle.md`).

## Suggested implementation order

Driven by what a title calls first. The step-4 runs (`tests/loader/README/step-4.md`) give the first calls
measured so far: `sceKernelGetProcParam` and the three `_sceKernelSetThread*` registrations (done,
`system/libs/kernel_rtld.c`); title A then stops at `_sceKernelRtldSetApplicationHeapAPI`, title B
at `sceKernelGetSanitizerMallocReplaceExternal`, both from `libc.prx`'s `DT_INIT`. Beyond that the
order below is a reasoned guess; the trap log of each run decides the real next function.
Since then (`tests/loader/README/step-4.md`, step 4): the functions the runs asked for from groups 1, 3
and 4 are written, group 5 whole, with the clocks and the direct-memory allocate / map; both titles' `libc.prx` init returns
(`20261107-151344-system`), title A stops at `__cxa_atexit` in a module's `DT_INIT`, title B at
`sceAudioOutInit` in its executable.

1. **`libc.prx` start-up hooks** (`modules.md`, `memory.md`, `time_process.md`):
   `_sceKernelRtldSetApplicationHeapAPI`, `sceKernelGetSanitizerMallocReplaceExternal` /
   `NewReplaceExternal`, `sceKernelIsAddressSanitizerEnabled`, `__stack_chk_guard`,
   `__stack_chk_fail`, `__progname`, `__error`, `_is_signal_return`.
2. **Loader-facing queries** (`modules.md`, `memory.md`): `sceKernelInternalMemoryGetModuleSegmentInfo`,
   `__elf_phdr_match_addr`, `sceKernelGetModuleInfoForUnwind`, `sceKernelGetModuleInfoFromAddr`,
   `sceSysmoduleGetModuleInfoForUnwind`, then `__tls_get_addr` (`threads_lifecycle_tls-hooks-tls.md`).
3. **The C heap's memory** (`memory.md`): `sceKernelMapNamedFlexibleMemory` (and `...Internal`),
   `sceKernelMprotect`, `sceKernelMunmap`, `sceKernelMlock`, `sceKernelReserveVirtualRange`,
   `sceKernelSetVirtualRangeName`, `sceKernelVirtualQuery`, `sceKernelIsStack`.
4. **Locks `libc.prx` takes** (`threads_sync_objects.md`, `modules.md`): mutex and mutexattr, the
   rwlock calls (including the three named NIDs), cond, TSD keys, once.
5. **Threads** (`threads_lifecycle_tls.md`): `scePthreadSelf`, attributes, `scePthreadCreate`,
   join / detach / exit, the thread-exit destructor hooks (`_sceLibcInternal*`,
   `_sceKernelRtldThreadAtexit*`, `__pthread_cxa_finalize`), names, affinity, yield.
6. **Time** (`time_process.md`): `clock_gettime`, `sceKernelGetProcessTime*`, sleeps, then the
   fixed-value flags (operation mode, Trinity mode, GPO).
7. **Direct memory** (`memory.md`): allocate, map (CPU and GPU VA at the same address), release,
   query; needed before the first GPU submission.
8. **Sync objects** (`sync.md`): event flags first (both titles' executables), then semaphores,
   event queues and user events (title A's executable); wait / wake on an address (title A's
   `libc.prx`) moves up to step 4 if `libc.prx`'s locks reach it first.
9. **Files** (`files.md`): the `/app0` mount and read-only path (`open`, `read`, `pread`, `stat`,
   `getdents`, close), then the APR reads, then writes on the other mounts.
10. **Modules at run time** (`modules.md`): `sceSysmoduleLoadModule` and friends,
    `sceKernelDlsym`, `sceKernelLoadStartModule` / `StopUnloadModule`.
11. **Network** (`network.md`): last; the 15 socket calls are imported by the executables only,
    not by `libc.prx`, so start-up does not need them.
