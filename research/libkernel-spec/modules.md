# libkernel spec: modules

Scope: the module-, unwind- and loader-facing imports of the two titles (dynamic symbol lookup,
module load / unload, module info for the unwinder and for `__cxa_finalize`, `libSceSysmodule`,
the `libSceLibcInternalExt` heap diagnostics that the title's own `libc.prx` calls back into the
system with), plus the twelve entries of this group that were unresolved NIDs. Eleven of them turn
out to be runtime-linker hooks, `__stack_chk_fail` and five POSIX `pthread_*` calls; they are
specified here because the group owns them. Sources, both evidence level 3 (`docs/PS5-ALIGNMENT.md`):
AnyPS5 commit `6c1efc7` (GPL-2.0-only, read only, no code copied) and Kyty commit `4733b7e`. The
mapping to Linux follows `sdk/PROPOSAL-title-loader.md` (approved 2026-11-07): Ariel's own loader
(`ariel-run`, option 1A), the title's `libc.prx` loaded like the executable (2A), Ariel's libraries
linked into `ariel-run` behind a NID table with traps for the missing (5A), title memory mapped at
the same address for the CPU and the GPU (4A).

## Cross-cutting facts

- **NID naming of the unresolved entries.** None of the twelve `?NID` strings appears as a literal
  in AnyPS5 (it exports by symbol name and derives the NID at build time). Kyty registers six of
  them by literal. All twelve were named by hashing every identifier in both trees with the NID
  function (SHA-1 of the name followed by a fixed 16-byte suffix, first 8 bytes reversed, base64
  with `+` / `-`: AnyPS5 `tools/nid_names.py:19-20`, `:32-34`, the same hash `ps5scan.py names`
  uses) and matching; each name below cites the line where the identifier occurs.
- **SCE kernel error form.** `0x80020000 | errno`, errno in FreeBSD numbering (AnyPS5
  `core/libs/prx/libkernel/KernelErrors.hpp:4-6`, `:8-35`; Kyty
  `source/emulator/include/Emulator/Libs/Errno.h:197` `KERNEL_ERROR_UNKNOWN` = 0x80020000, `:213`
  `KERNEL_ERROR_EBUSY` = 0x80020010). Used here: `EPERM` 0x80020001, `ENOENT` 0x80020002, `ESRCH`
  0x80020003, `EFAULT` 0x8002000e, `EBUSY` 0x80020010, `EINVAL` 0x80020016.
- **POSIX-named functions return the bare errno, not the SCE code.** The `pthread_*` exports
  return `code & 0xffff` of the underlying `scePthread*` result (AnyPS5
  `core/libs/prx/libkernel/Pthread/Posix/Common.hpp:19-21`; Kyty `Errno.h:37-43`
  `POSIX_PTHREAD_CALL` through `KernelToPosix`, `Errno.h:192-195`, which maps anything outside the
  SCE range to 1062). Syscall-style POSIX calls return -1 and set errno (Kyty `Errno.h:11-21`).
- **errno numbers are FreeBSD's, not Linux's.** AnyPS5 uses `ENOTSUP` 45 and `ETIMEDOUT` 60
  (`Pthread/Posix/Common.hpp:16-17`); Linux has 95 and 110. Every Linux errno that reaches the title
  is translated (one table in Ariel, shared by all groups).
- **`libSceSysmodule` errors** are their own facility: `SCE_SYSMODULE_ERROR_INVALID_VALUE`
  0x805A1000, `SCE_SYSMODULE_ERROR_UNLOADED` 0x805A1001 (AnyPS5
  `core/libs/prx/libSceSysmodule/Export.cpp:30-31`).
- **Handles.** A module handle (`SceKernelModule`) is an `int32` (AnyPS5 `core/libs/SceTypes.hpp:36`);
  Kyty uses its loader's per-program `unique_id` (`source/emulator/src/Libs/LibKernel.cpp:152`). A
  sysmodule id is a `uint16` for the public calls (AnyPS5 `libSceSysmodule/Export.cpp:218`,
  `:234`, `:265`; Kyty `source/emulator/src/Libs/LibSysmodule.cpp:17`, `:26`, `:51`). A pthread key
  is an `int`; a `pthread_rwlock_t` / `pthread_cond_t` is a pointer to a private object, null
  until initialised (AnyPS5 `SceTypes.hpp:200`, `:202`, `:205`).
- **Module info layouts** (AnyPS5 `SceTypes.hpp`, with `static_assert`s):
  `SceKernelModuleSegmentInfo {u64 address; u32 size; i32 prot}` (`:232-236`), prot bits R=1, W=2,
  X=4 (`Module/src/ModuleInfo.cpp:46-48`).
  `ModuleInfoEx` (`:251-276`), size 0x1A8: `st_size` u64; `name[256]`; `id` (handle) at 0x108;
  `tls_index` u32; `tls_init_addr` u64; `tls_init_size`, `tls_size`, `tls_offset`, `tls_align` u32;
  `init_proc_addr`, `fini_proc_addr`, `reserved1`, `reserved2` u64; `eh_frame_hdr_addr` at 0x148,
  `eh_frame_addr` u64; `eh_frame_hdr_size`, `eh_frame_size` u32; `segments[4]` at 0x160;
  `segment_count`, `ref_count` u32. Kyty's view of the same buffer (`LibKernel.cpp:87-93`, packed):
  `u64 size; u64 info[32]; KernelModule handle; u8 pad[156]` = 0x1A8 with the handle at 0x108, so
  the two agree on size and on the handle's offset.
  `ModuleInfoForUnwind` (`SceTypes.hpp:278-286`): `st_size` u64; `name[256]`; `eh_frame_hdr_addr`,
  `eh_frame_addr`, `eh_frame_size`, `seg0_addr`, `seg0_size` u64 (0x130 bytes by its field sizes; no
  assert in the source).
- **`eh_frame` from `PT_GNU_EH_FRAME`.** The header's version byte must be 1, byte 1 encodes
  `eh_frame_ptr`, the pointer is at offset 4 (AnyPS5 `Module/EhFrame.hpp:86-93`); the frame size is
  found by walking the CIE/FDE length words to the zero terminator (`EhFrame.hpp:72-78`) and the
  reported `eh_frame_size` adds the 4-byte terminator (`Module/src/ModuleInfo.cpp:45`, `:301-304`).
- **Ariel's module table.** Everything below reads one structure the loader keeps for every module
  it maps (executable, `libc.prx`, any `.prx` the title loads later): handle, name, base, the
  `PT_LOAD` segments with prot, `PT_TLS` and the TLS module index, `PT_GNU_EH_FRAME` with the derived
  `eh_frame` range, `DT_INIT` / `DT_FINI`, the export table (`<NID>#<lib>#<mod>` symbols), and a
  "title / system" flag. Ariel's own libraries are not mapped modules; they are rows of the NID
  table, grouped by library name.

## Summary

| Function | Library | Used by | Class | Ariel on Linux (one line) |
|---|---|---|---|---|
| sceLibcInternalBacktraceForGame | libSceLibcInternalExt | A, B (libc.prx) | stub | Log the heap name and the caller as module+offset; return |
| sceLibcInternalHeapErrorReportForGame | libSceLibcInternalExt | A, B (libc.prx) | stub | Log heap, block, error code (and the mspace name); return |
| ?NWtTN10cJzE = sceLibcHeapGetTraceInfo | libSceLibcInternalExt | A, B (libc.prx) | stub | Fill the 32-byte info with pointers to Ariel-owned zeroed storage |
| ?6BpEZuDT7YI = pthread_key_delete | libScePosix | A (exe) | adapt | Same key table as `scePthreadKeyDelete`; bare FreeBSD errno |
| ?RXXqi4CtF8w = pthread_cond_destroy | libScePosix | A (exe) | adapt | `scePthreadCondDestroy` path; null -> EINVAL; bare errno |
| sceSysmoduleGetModuleInfoForUnwind | libSceSysmodule | A, B (libc.prx) | ariel | Same lookup as `sceKernelGetModuleInfoForUnwind` |
| sceSysmoduleIsLoaded | libSceSysmodule | A (exe) | ariel | Answer from the sysmodule refcount; 0x805A1001 when not loaded |
| sceSysmoduleLoadModule | libSceSysmodule | A, B (exe) | ariel | Refcount++ and log id/name; libraries are already linked in |
| sceSysmoduleUnloadModule | libSceSysmodule | A (exe) | ariel | Refcount--; 0x805A1001 when not loaded |
| __elf_phdr_match_addr | libkernel | A, B (libc.prx) | ariel | 1 if addr is in an executable segment of the module `info->id` names |
| sceKernelDlsym | libkernel | A (exe) | ariel | NID of the name -> the module's export table (or the NID table) |
| sceKernelGetModuleInfoForUnwind | libkernel | A, B (libc.prx) | ariel | Name, `eh_frame_hdr`, `eh_frame` range, first segment from the module table |
| sceKernelGetModuleInfoFromAddr | libkernel | A, B (libc.prx) | ariel | Fill `ModuleInfoEx` from the module table; flags 1 / 2 |
| sceKernelLoadStartModule | libkernel | A (exe) | ariel | Map + relocate + bind + TLS a `/app0` prx, run its init, return handle |
| sceKernelStopUnloadModule | libkernel | A (exe) | ariel | Atexit check, run fini, unmap, release BOs and TLS index |
| ?EgmLo6EWgso = pthread_rwlock_unlock | libkernel | A, B (libc.prx) | adapt | Lazy-create the rwlock object, `pthread_rwlock_unlock`, bare errno |
| ?Ou3iL1abvng = __stack_chk_fail | libkernel | A, B (exe, libc.prx) | host | Report the caller and `abort()` |
| ?WhCc1w3EhSI = _sceKernelSetThreadAtexitReport | libkernel | B (libc.prx) | adapt | Store once; called by StopUnloadModule on EBUSY |
| ?crb5j7mkk1c = _is_signal_return | libkernel | A, B (libc.prx) | stub | Return 0 (no signal trampoline the unwinder must step over yet) |
| ?iGjsr1WAtI0 = pthread_rwlock_rdlock | libkernel | A, B (libc.prx) | adapt | Lazy-create, `pthread_rwlock_rdlock`, bare errno |
| ?p5EcQeEeJAE = _sceKernelRtldSetApplicationHeapAPI | libkernel | A, B (libc.prx) | ariel | Store libc's 10 allocator pointers; loader keeps glibc's heap |
| ?pB-yGZ2nQ9o = _sceKernelSetThreadAtexitCount | libkernel | B (libc.prx) | adapt | Store once; consulted by StopUnloadModule |
| ?rNhWz+lvOMU = _sceKernelSetThreadDtors | libkernel | B (libc.prx) | adapt | Store once; call at every guest thread's exit before key destructors |
| ?sIlRvQqsN2Y = pthread_rwlock_wrlock | libkernel | A, B (libc.prx) | adapt | Lazy-create, `pthread_rwlock_wrlock`, bare errno |

## Functions

### sceLibcInternalBacktraceForGame
- **Signature:** `void sceLibcInternalBacktraceForGame(const char *heapName)` (AnyPS5).
- **PS5:** libc asks the system to print a backtrace when its heap reports a problem; AnyPS5 only
  prints the heap name and its caller's return address.
- **Errors:** none (void).
- **Ariel:** log the heap name and the return address resolved to `module+offset` through the
  module table; walking the guest stack further can use the same `eh_frame` data as below. Return.
- **Sources:** AnyPS5 `core/libs/prx/libc/include/Api.hpp:441`, `core/libs/prx/libc/src/HeapDiagnostics.cpp:71-74`. Not in Kyty.

### sceLibcInternalHeapErrorReportForGame
- **Signature:** `void sceLibcInternalHeapErrorReportForGame(void *heap, void *block, uint32_t error)` (AnyPS5).
- **PS5:** libc reports a heap corruption. AnyPS5 reads the mspace name at offset 0x3B0 and the
  mspace number at 0x3F4 of `heap`, names error 1 "segment out of range", prints a `[SceLibc]`
  report with pid / tid and returns (it does not abort).
- **Errors:** none (void).
- **Ariel:** log heap, block, error and the mspace name (offsets as above, level 3, unverified),
  plus the caller as `module+offset`; return, as AnyPS5 does. Whether the PS5 terminates the
  title here is not in the sources.
- **Sources:** AnyPS5 `core/libs/prx/libc/include/Api.hpp:442`, `HeapDiagnostics.cpp:37-39`, `:76-92`. Not in Kyty.

### ?NWtTN10cJzE = sceLibcHeapGetTraceInfo
- **Name:** Kyty registers the NID literal as `LibcInternalExt::LibcHeapGetTraceInfo`; the hash
  matches the identifier `sceLibcHeapGetTraceInfo` in AnyPS5.
- **Signature:** `void sceLibcHeapGetTraceInfo(Info *info)`; `Info` is 32 bytes: `u64 size; u32
  unknown1; u32 unknown2; u64 *mspace_atomic_id_mask; u64 *mstate_table` (Kyty; AnyPS5 asserts
  size 32 and offsets 16 / 24).
- **PS5:** the system hands libc two pieces of storage for heap tracing: an atomic id mask and a
  table of mstate pointers. Kyty requires `size == 32`; AnyPS5 also zeroes `unknown2`. The table
  has 64 entries in Kyty and 65 in AnyPS5.
- **Errors:** none (void); both sources stop on a wrong `size`.
- **Ariel:** static, zeroed `u64` mask and a 65-entry `u64` table (the larger of the two), filled
  into `info`; a wrong `size` is logged and stops the title (a layout we do not know).
- **Sources:** Kyty `source/emulator/src/Libs/LibC.cpp:125`, `:127-128`, `:130-137`, `:139-146`,
  `:151`; AnyPS5 `core/libs/prx/libSceLibcInternal/Export.cpp:1010-1012`,
  `core/libs/prx/libc/src/HeapDiagnostics.cpp:26-35`, `:61-69`.
- **Open:** the table size (64 vs 65); what writes `unknown1`.

### ?6BpEZuDT7YI = pthread_key_delete
- **Name:** Kyty registers the literal as `Posix::pthread_key_delete` (library "Posix" in module
  libkernel); the hash matches `pthread_key_delete` in AnyPS5.
- **Signature:** `int pthread_key_delete(pthread_key_t key)`, key an `int`.
- **PS5:** `scePthreadKeyDelete` with the result turned into a bare errno.
- **Errors:** bare FreeBSD errno (e.g. `EINVAL` 22 for an unknown key; FreeBSD semantics, not
  checked in a source).
- **Ariel:** the same key table as `scePthreadKeyCreate` / `scePthreadKeyDelete` (sync / threads
  group), so keys created by either name work with both; return the errno form.
- **Sources:** Kyty `source/emulator/src/Libs/LibKernel.cpp:448`, `:490`,
  `source/emulator/src/Kernel/Pthread.cpp:2652-2657`; AnyPS5
  `core/libs/prx/libkernel/include/Api.hpp:548`, `Pthread/Posix/Tsd.cpp:23-25`.

### ?RXXqi4CtF8w = pthread_cond_destroy
- **Name:** the hash matches `pthread_cond_destroy` in AnyPS5 (`libkernel/include/Api.hpp:427`)
  and in a third-party header in Kyty; Kyty does not register this NID.
- **Signature:** `int pthread_cond_destroy(pthread_cond_t *cond)`.
- **PS5 (AnyPS5):** null `cond` returns `EINVAL` (22); otherwise `scePthreadCondDestroy`, and an
  SCE kernel error becomes its low 16 bits.
- **Errors:** `EINVAL`; `EBUSY` while waited on (FreeBSD semantics, not checked in a source).
- **Ariel:** destroy the private object behind `*cond` through the same code as
  `scePthreadCondDestroy`; a null object (statically initialised, never used) returns 0
  (FreeBSD semantics, not checked in a source).
- **Sources:** AnyPS5 `core/libs/prx/libkernel/Pthread/Posix/Cond.cpp:13-20`, `:26-29`.

### sceSysmoduleGetModuleInfoForUnwind
- **Signature:** `int sceSysmoduleGetModuleInfoForUnwind(uint64_t addr, int flags, ModuleInfoForUnwind *info)` (AnyPS5).
- **PS5:** the same answer as `sceKernelGetModuleInfoForUnwind`, from the sysmodule library; the
  title's `libc.prx` imports it (its only `libSceSysmodule` import). AnyPS5 ignores `flags`; on
  Linux it reports the host mapping that contains `addr` with all `eh_frame` fields 0, and throws
  when nothing contains `addr`.
- **Errors:** not in the sources (AnyPS5 throws instead of returning).
- **Ariel** (`system/libs/kernel_unwind.c`): the same lookup as `sceKernelGetModuleInfoForUnwind`
  below; an address nothing holds stops the run (AnyPS5 throws; the console's answer is not known).
  Title A's `libc.prx` calls it after the libkernel call, for the same PC + 1.
- **Sources:** AnyPS5 `core/libs/prx/libSceSysmodule/include/Api.hpp:7`, `Export.cpp:115-173`, `:179-185`. Not in Kyty.
- **Open:** its real error code; whether `flags` matters.

### sceSysmoduleIsLoaded
- **Signature:** `int sceSysmoduleIsLoaded(uint16_t id)`.
- **PS5 (AnyPS5):** a non-public id returns 0x805A1000; an id that is public but not in its table
  returns 0 (logged); otherwise 0 when the load count is at least 1, else 0x805A1001. Kyty always
  returns 0.
- **Errors:** 0x805A1000 invalid id, 0x805A1001 not loaded.
- **Ariel:** a per-id load count kept by `sceSysmoduleLoadModule` / `UnloadModule`; answer as
  AnyPS5 does. The public-id list and id -> library-name table exist in AnyPS5
  (`ModuleTable.hpp:7`, `:358`); Ariel needs only the ids the titles pass, read from the dumps.
- **Sources:** AnyPS5 `core/libs/prx/libSceSysmodule/Export.cpp:30-31`, `:39-45`, `:218-232`,
  `ModuleTable.hpp:7`, `:358`; Kyty `source/emulator/src/Libs/LibSysmodule.cpp:51-58`, `:67`.

### sceSysmoduleLoadModule
- **Signature:** `int sceSysmoduleLoadModule(uint16_t id)`.
- **PS5:** loads a system library into the process so its exports can be used. AnyPS5: non-public
  id -> 0x805A1000; unknown public id -> 0 (logged); else count++ and 0. Kyty: always 0.
- **Errors:** 0x805A1000.
- **Ariel:** the libraries are linked into `ariel-run` (option 5A) and every import was bound or
  trapped when the title was loaded, so loading is a count and a log line with the id and library
  name. An id whose library Ariel lacks still returns 0 (option 6: what is missing answers as the
  absent / offline state, and its functions trap with their names when called).
- **The sources disagree** (stated 2026-11-13, C5): AnyPS5 refuses a non-public id with
  0x805A1000, Kyty answers 0 for every id; both are rank 6 (one emulator each, neither measured),
  so no rank decides. Ariel takes Kyty's 0 for every id (option 6 above); a missing library's
  functions still trap when called, so the 0 hides nothing a title then uses. Open: whether any
  title loads a non-public id (a console's answer would settle it).
- **Sources:** AnyPS5 `libSceSysmodule/Export.cpp:234-245`; Kyty `LibSysmodule.cpp:13`, `:17-24`, `:66`.

### sceSysmoduleUnloadModule
- **Signature:** `int sceSysmoduleUnloadModule(uint16_t id)`.
- **PS5 (AnyPS5):** non-public -> 0x805A1000; unknown -> 0; not loaded -> 0x805A1001; else count--.
  Kyty: always 0.
- **Errors:** 0x805A1000, 0x805A1001.
- **Ariel:** count-- as AnyPS5; nothing is unmapped.
- **Sources:** AnyPS5 `libSceSysmodule/Export.cpp:265-280`; Kyty `LibSysmodule.cpp:26-33`, `:64`.

### __elf_phdr_match_addr
- **Signature:** AnyPS5 `int __elf_phdr_match_addr(dl_phdr_info *phdr_info, void *addr)`; Kyty
  `int elf_phdr_match_addr(ModuleInfo *m, uint64_t dtor_vaddr)`.
- **PS5:** libc asks whether an address (Kyty's name: a destructor's address) belongs to a given
  module, i.e. which atexit / thread-atexit entries go with the module being finalised. The
  sources model it differently: Kyty finds the module that contains the address and returns 1 if
  its handle equals the handle at offset 0x108 of `m`; AnyPS5, when the first argument is a
  `ModuleInfoEx` (`st_size == 0x1A8`), returns 1 if the address lies in one of its executable
  segments (with room for a pointer), and otherwise treats the argument as a `dl_phdr_info` and
  checks its executable `PT_LOAD`s.
- **Errors:** returns 0 / 1 only; both sources stop on a null first argument.
- **Ariel:** look up the module containing `addr` in the module table; 1 if that module's handle
  equals `info->id` and `addr` is in one of its `PF_X` `PT_LOAD`s, else 0. For code addresses the
  two source models agree with this.
- **Sources:** AnyPS5 `core/libs/prx/libkernel/Module/src/Module.cpp:330-351`; Kyty
  `source/emulator/src/Libs/LibKernel.cpp:87-93`, `:348-363`, `:653`.
- **Open:** whether the PS5's `libc.prx` passes a `ModuleInfoEx` it got from
  `sceKernelGetModuleInfoFromAddr` (Kyty's model) or something else; a board run logs it.

### sceKernelDlsym
- **Signature:** `int sceKernelDlsym(SceKernelModule handle, const char *symbol, void **addr)` (AnyPS5).
- **PS5 (AnyPS5):** looks up a symbol by name in one module, or in the global scope when
  `handle` is 0; the lookup tries the name and then the NID computed from it.
- **Errors:** null `symbol` or `addr` -> `EFAULT` 0x8002000e; not found -> `ESRCH` 0x80020003
  (AnyPS5's test checks 0x80020003).
- **Ariel:** compute the NID of `symbol` (the hash in Cross-cutting facts); for a mapped module
  search its export table for `<NID>#...`; for handle 0 search the executable and then every
  module in load order; for a handle that names an Ariel library (see `sceKernelLoadStartModule`)
  search the NID table rows of that library. Return the address; a miss returns `ESRCH` and is
  logged with the name, since a title that probes with dlsym usually has a fallback.
- **Implemented (2026-11-07, `kernel_module.c`, `nid.c`, loader `ariel_module_dlsym`):** as above;
  handle 0 skips the second `libc.prx` instance (it stands in for a system library) and, after the
  title's modules, searches Ariel's NID table in any library (the system libraries a PS5 process
  has in its global scope). The NID is computed by Ariel's own SHA-1 (FIPS 180-4); `test_nid`
  checks it against all 969 rows of `nid_names.tsv`. `*addr` is left alone on a miss. First use
  (title A, `Il2cppUserAssemblies.prx+0x2b6fa3`): `sceKernelDlsym(0, "scriptingGetMem", &p)` with a
  default already stored in `p`; nothing in the title exports it (the executable has no export
  table), so `ESRCH` and IL2CPP keeps its default.
- **Sources:** AnyPS5 `core/libs/prx/libkernel/include/Api.hpp:385`, `Module/src/Module.cpp:171-179`,
  `Module/src/DynamicLoader.cpp:190-192`, `:508-540`, `core/libs/tests/GuestDynamicLoader.cpp:134-139`. Not in Kyty.

### sceKernelGetModuleInfoForUnwind
- **Signature:** `int sceKernelGetModuleInfoForUnwind(uint64_t addr, int flags, ModuleInfoForUnwind *info)` (AnyPS5).
- **PS5:** the unwinder in `libc.prx` (C++ exceptions, backtraces) asks which module holds a PC
  and where its `eh_frame_hdr` / `eh_frame` are. AnyPS5 ignores `flags`. It sets `st_size`,
  `name`, `eh_frame_hdr_addr` (the `PT_GNU_EH_FRAME` address), `eh_frame_addr` and
  `eh_frame_size` (frames plus the 4-byte terminator). For `seg0_*` its two Unix paths differ:
  the macOS path reports the module's first `PT_LOAD`, the Linux path the host mapping that
  contains `addr`.
- **Errors:** null `info` -> `EFAULT`; no module contains `addr` -> `ESRCH`.
- **Ariel** (`system/libs/kernel_unwind.c`, done 2026-11-07): from the module table: the file name,
  the `PT_GNU_EH_FRAME` address, `eh_frame_addr` decoded from the header's `eh_frame_ptr` (title A's
  modules: version 1, pcrel sdata4), `eh_frame_size` by walking the records to the zero terminator
  (included, firmware 13.60), `seg0` = the first `PT_LOAD`. An address in no title module but in a
  host image (Ariel's own code: `ariel-run`, glibc) reports that image, found by `dl_iterate_phdr`,
  with its own `PT_GNU_EH_FRAME` and an **empty name**, as the console reports its system modules
  (libkernel, libSceLibcInternal, 13.60): Ariel's code plays their part, and the title's unwinder
  (LLVM libunwind) walks Ariel's frames by their own x86-64 call-frame information. Without it, an
  `ESRCH` for an Ariel PC sent libunwind to its frame-pointer fallback, which read Ariel's `rbp`
  (gcc -O2 keeps no frame pointer) and faulted (`20261107-201302-system`, `libc.prx+0x37405`).
  Nothing holding the address: `ESRCH`, `st_size` 0 (13.60).
- **Seen** (`20261107-201605-system`): title A's IL2CPP walks the whole main-thread stack (its
  managed stack trace) through `ariel-run` (+0x185b, where Ariel calls the title's entry),
  `__libc_start_main` and `_start`, where the walk ends cleanly; then the exception is caught in
  the title's frames and the title goes on.
- **Test** (`system/test_unwind.c`, 23 checks in `make -C system check`): a module built in memory
  (header, CIE, FDE, terminator), the ESRCH / EFAULT answers, the host image of the test's own
  `main` through both calls (empty name, an `.eh_frame`); control: an `eh_frame_ptr` 4 bytes off
  must be seen.
- **Sources:** AnyPS5 `core/libs/prx/libkernel/include/Api.hpp:386`, `Module/src/Module.cpp:142-150`,
  `:181-183`, `:207-279`, `Module/EhFrame.hpp:72-93`, `core/libs/SceTypes.hpp:278-286`. Not in Kyty.
- **Open:** `seg0` = first segment vs the segment that holds `addr` (the macOS path says the
  first); a C++ throw in the title on the board decides it. What the guest unwinder does on
  `ESRCH` at an Ariel frame (stop cleanly or `terminate`) is not in the sources.

### sceKernelGetModuleInfoFromAddr
- **Signature:** AnyPS5 `int sceKernelGetModuleInfoFromAddr(uint64_t address, int flags, ModuleInfoEx *info)`;
  Kyty `int KernelGetModuleInfoFromAddr(uint64_t addr, int n, ModuleInfo *r)`.
- **PS5:** describes the module containing an address. AnyPS5: `flags` must be 1 or 2, otherwise
  the struct is zeroed and `EINVAL` returned; flags 2 also refuses system (non-title) modules with
  `ESRCH`. Filled from the program headers: `name` (file name), `id`, `tls_index` (TLS module id),
  up to 4 `PT_LOAD` segments with prot, `tls_init_addr` / `tls_init_size` (`p_filesz`) /
  `tls_size` (`p_memsz`) / `tls_align` from `PT_TLS`, the `eh_frame` fields from
  `PT_GNU_EH_FRAME`, `init_proc_addr` / `fini_proc_addr` from `DT_INIT` / `DT_FINI`,
  `ref_count` 1; `st_size` is left 0 in the output (its test checks this). Kyty supports only
  `n == 2` and fills only the handle at 0x108.
- **Errors:** AnyPS5: `EINVAL` bad flags, `EFAULT` null `info`, `ESRCH` not found (struct zeroed).
  Kyty returns -1 when not found.
- **Ariel:** fill every field above from the module table; `tls_offset` 0 (the sources do not set
  it); title modules = the executable and modules loaded from the dump; addresses in `ariel-run`
  -> `ESRCH` for both flags. Kyty only ever saw flags 2 from a title's libc, an indication that
  `libc.prx` uses 2 (level 3).
- **Sources:** AnyPS5 `core/libs/prx/libkernel/Module/src/ModuleInfo.cpp:45-48`, `:281-314`,
  `:557-591`, `core/libs/SceTypes.hpp:232-276`, `core/libs/tests/GuestModuleInfo.cpp:181-211`;
  Kyty `source/emulator/src/Libs/LibKernel.cpp:87-93`, `:285-311`, `:652`.
- **Open:** whether `st_size` must be echoed back; `tls_offset` semantics.

### sceKernelLoadStartModule
- **Signature:** `SceKernelModule sceKernelLoadStartModule(const char *path, size_t args, const void *argp, uint32_t flags, const SceKernelLoadModuleOpt *opt, int *res)`;
  `SceKernelLoadModuleOpt {size_t size}` (both sources).
- **PS5:** loads a module, links it, runs its start routine with `(args, argp)` and returns its
  handle, the start routine's result in `*res`. Kyty: loads the program, relocates, calls the
  module's `DT_INIT` with `(args, argp, NULL)`, stops on `flags != 0`, `opt != NULL` or a negative
  start result. AnyPS5 maps `/system/common/lib/<name>.sprx` to its own library of that name.
- **Errors:** null path -> `EFAULT`; the module cannot be loaded -> `ENOENT` 0x80020002 (AnyPS5,
  also for a missing system module in its test). Returned as the handle value (negative).
- **Ariel:** `/app0/...` -> the dump folder. For a title module, the same path `libc.prx` takes at
  start: map its segments as userptr BOs at their load addresses (option 4A), apply relocations,
  bind imports by NID (missing ones bind to the named trap), give it a TLS module index (dynamic
  TLS through Ariel's `__tls_get_addr`, option 3A), add it to the module table, call `DT_INIT` as
  `int f(size_t, const void *, NULL)`, store the result in `*res`, return the handle. For a
  `/system/common/lib/` path whose library has rows in the NID table, return a handle naming that
  library (no code is mapped); otherwise `ENOENT`. `flags` and `opt` other than 0 / NULL are
  logged.
- **Sources:** AnyPS5 `core/libs/prx/libkernel/Module/src/Module.cpp:157-166`, `:300-315`,
  `core/libs/SceTypes.hpp:77-79`, `core/libs/tests/GuestDynamicLoader.cpp:205-208`; Kyty
  `source/emulator/src/Libs/LibKernel.cpp:136-170`, `:669`,
  `source/emulator/src/Loader/RuntimeLinker.cpp:1028-1041`.
- **Open:** loading the same path twice (new handle or a reference count); the flag values.

### sceKernelStopUnloadModule
- **Signature:** `int sceKernelStopUnloadModule(SceKernelModule handle, size_t args, const void *argp, uint32_t flags, const SceKernelUnloadModuleOpt *opt, int *res)`.
- **PS5 (Kyty):** if libc's thread-atexit count for the module is above 0, call the atexit report
  hook and return `EBUSY` 0x80020010; else run `DT_FINI` with `(args, argp)`, put its result in
  `*res` and unload. AnyPS5 just closes the module, `ESRCH` for a bad handle.
- **Errors:** `EBUSY`, `ESRCH`.
- **Ariel:** as Kyty, with the hooks registered through `_sceKernelSetThreadAtexitCount` /
  `Report`; then unmap the segments, free their BOs, release the TLS index and drop the module
  from the table. A library handle (no code) only drops the handle.
- **Sources:** Kyty `source/emulator/src/Libs/LibKernel.cpp:172-212`, `:663`,
  `source/emulator/src/Loader/RuntimeLinker.cpp:1044-1057`; AnyPS5 `Module/src/Module.cpp:317-324`.

### ?EgmLo6EWgso = pthread_rwlock_unlock
- **Name:** the hash matches `pthread_rwlock_unlock` in AnyPS5 (`libkernel/include/Api.hpp:480`);
  Kyty has the function but does not register this NID.
- **Signature:** `int pthread_rwlock_unlock(pthread_rwlock_t *rwlock)`.
- **PS5 (AnyPS5):** a null object behind `rwlock` (static initialiser) is created on first use,
  then `scePthreadRwlockUnlock`, the SCE error turned into the bare errno.
- **Errors:** bare errno (`EPERM` 1 when not held: FreeBSD semantics, not checked in a source).
- **Ariel:** private object holding a Linux `pthread_rwlock_t`, created lazily with an atomic
  compare-and-swap; Linux errno translated to FreeBSD numbers.
- **Sources:** AnyPS5 `core/libs/prx/libkernel/Pthread/Posix/Rwlock.cpp:20-37`, `:144-147`;
  Kyty `source/emulator/src/Kernel/Pthread.cpp:2631-2636`.

### ?Ou3iL1abvng = __stack_chk_fail
- **Name:** Kyty registers the literal as `LibKernel::stack_chk_fail`; the hash matches
  `__stack_chk_fail` in AnyPS5.
- **Signature:** `void __stack_chk_fail(void)`, no return.
- **PS5:** called by stack-protector code on a corrupted canary; Kyty exits with "stack fail",
  AnyPS5 aborts.
- **Errors:** none.
- **Ariel:** log the return address as `module+offset` and `abort()`.
- **Sources:** Kyty `source/emulator/src/Libs/LibKernel.cpp:118-123`, `:659`; AnyPS5
  `core/libs/prx/libc/src/Process.cpp:248-250`.

### ?WhCc1w3EhSI = _sceKernelSetThreadAtexitReport
- **Name:** Kyty registers the literal as `LibKernel::KernelSetThreadAtexitReport`; the hash
  matches `_sceKernelSetThreadAtexitReport` in AnyPS5.
- **Signature:** `void _sceKernelSetThreadAtexitReport(void (*report)(SceKernelModule))`.
- **PS5:** libc registers a function that reports a module's pending thread-atexit entries; Kyty
  calls it from `sceKernelStopUnloadModule` before returning `EBUSY`. Both sources refuse a
  second registration (AnyPS5 also a null one).
- **Errors:** none (void).
- **Ariel:** store it once (a second call is logged); used by `sceKernelStopUnloadModule`.
- **Sources:** Kyty `LibKernel.cpp:32`, `:104`, `:188-195`, `:396-403`, `:667`; AnyPS5
  `core/libs/prx/libkernel/System/src/Rtld.cpp:161-163`, `Pthread/src/Thread.cpp:811-817`,
  `core/libs/SceTypes.hpp:210`.

### ?crb5j7mkk1c = _is_signal_return
- **Name:** the hash matches `_is_signal_return` in AnyPS5 (`libkernel/include/Api.hpp:777`). Not in Kyty.
- **Signature:** `int _is_signal_return(uint64_t pc)`.
- **PS5:** the unwinder asks whether a PC is the signal-return trampoline (so a signal frame can be
  stepped over). AnyPS5 always answers 0.
- **Errors:** none.
- **Ariel:** return 0. If Ariel later delivers guest signals through a trampoline of its own,
  return 1 for that trampoline's address.
- **Sources:** AnyPS5 `core/libs/prx/libkernel/System/src/Signals.cpp:865-868`.

### ?iGjsr1WAtI0 = pthread_rwlock_rdlock
- **Name:** the hash matches `pthread_rwlock_rdlock` in AnyPS5 (`libkernel/include/Api.hpp:473`); not registered by Kyty.
- **Signature:** `int pthread_rwlock_rdlock(pthread_rwlock_t *rwlock)`.
- **PS5 (AnyPS5):** lazy creation as for unlock, then `scePthreadRwlockRdlock`, bare errno.
- **Errors:** bare errno (`EDEADLK` 11 when the caller holds the write lock: FreeBSD semantics,
  not checked in a source).
- **Ariel:** as `pthread_rwlock_unlock`, with `pthread_rwlock_rdlock`.
- **Sources:** AnyPS5 `Pthread/Posix/Rwlock.cpp:29-37`, `:101-104`; Kyty `Pthread.cpp:2624-2629`.

### ?p5EcQeEeJAE = _sceKernelRtldSetApplicationHeapAPI
- **Name:** Kyty registers the literal as `LibKernel::KernelRtldSetApplicationHeapAPI`; the hash
  matches `_sceKernelRtldSetApplicationHeapAPI` in AnyPS5.
- **Signature:** `void _sceKernelRtldSetApplicationHeapAPI(void *api[])`.
- **PS5:** libc hands the runtime linker its allocator so that the linker's own allocations come
  from the title's heap. AnyPS5 copies 10 pointers, requires entries 0 and 1 (malloc, free) and
  refuses to replace an active set with a different one. Kyty prints 10 entries and names
  entry 0 malloc, 1 free, 6 posix_memalign.
- **Errors:** none (void).
- **Ariel:** store the 10 pointers and log them. The loader keeps allocating from glibc: Ariel's
  linker state lives outside the title's address-space budget, and nothing in the sources says
  the PS5 hands linker-allocated memory to the title.
- **Sources:** Kyty `source/emulator/src/Libs/LibKernel.cpp:232-244`, `:660`; AnyPS5
  `core/libs/prx/libkernel/System/src/Rtld.cpp:33-34`, `:100-111`, `:145-147`.
- **Open:** whether dynamic TLS blocks (`__tls_get_addr`) must come from this heap; the meaning
  of entries 2-5 and 7-9.

### ?pB-yGZ2nQ9o = _sceKernelSetThreadAtexitCount
- **Name:** Kyty registers the literal as `LibKernel::KernelSetThreadAtexitCount`; the hash
  matches `_sceKernelSetThreadAtexitCount` in AnyPS5.
- **Signature:** `void _sceKernelSetThreadAtexitCount(int (*count)(SceKernelModule))`.
- **PS5:** libc registers a function returning how many thread-atexit entries a module still
  has; Kyty consults it in `sceKernelStopUnloadModule`. Second registration refused in both.
- **Errors:** none (void).
- **Ariel:** store once; used by `sceKernelStopUnloadModule`.
- **Sources:** Kyty `LibKernel.cpp:31`, `:103`, `:188`, `:387-394`, `:661`; AnyPS5
  `System/src/Rtld.cpp:157-159`, `Pthread/src/Thread.cpp:803-809`, `core/libs/SceTypes.hpp:209`.

### ?rNhWz+lvOMU = _sceKernelSetThreadDtors
- **Name:** Kyty registers the literal as `LibKernel::KernelSetThreadDtors`; the hash matches
  `_sceKernelSetThreadDtors` in AnyPS5.
- **Signature:** `void _sceKernelSetThreadDtors(void (*dtors)(void))`.
- **PS5:** libc registers the routine that runs `thread_local` destructors; libkernel calls it at
  every thread's exit, before the pthread-key destructors (AnyPS5), or in the thread cleanup
  (Kyty). Second registration refused in both.
- **Errors:** none (void).
- **Ariel:** store once; Ariel's thread start wrapper (the one that installs the title's TLS block,
  option 3A) calls it when a guest thread returns or calls `scePthreadExit`, before running key
  destructors. The main thread's exit path goes through libc's own `exit`.
- **Sources:** Kyty `source/emulator/include/Emulator/Kernel/Pthread.h:63`,
  `source/emulator/src/Kernel/Pthread.cpp:1913-1922`, `:2418-2428`, `LibKernel.cpp:664`; AnyPS5
  `System/src/Rtld.cpp:165-167`, `Pthread/src/Thread.cpp:795-801`, `:819-829`.

### ?sIlRvQqsN2Y = pthread_rwlock_wrlock
- **Name:** the hash matches `pthread_rwlock_wrlock` in AnyPS5 (`libkernel/include/Api.hpp:481`); not registered by Kyty.
- **Signature:** `int pthread_rwlock_wrlock(pthread_rwlock_t *rwlock)`.
- **PS5 (AnyPS5):** lazy creation, then `scePthreadRwlockWrlock`, bare errno.
- **Errors:** bare errno (`EDEADLK` 11 when already held by the caller: FreeBSD semantics, not
  checked in a source).
- **Ariel:** as `pthread_rwlock_unlock`, with `pthread_rwlock_wrlock`.
- **Sources:** AnyPS5 `Pthread/Posix/Rwlock.cpp:29-37`, `:149-152`; Kyty `Pthread.cpp:2638-2643`.
