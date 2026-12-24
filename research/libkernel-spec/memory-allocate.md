# libkernel spec: memory, allocation, queries, sanitizer and module hooks

Part of [libkernel spec: memory](memory.md).

### sceKernelAllocateDirectMemory

- **Signature**: `int sceKernelAllocateDirectMemory(int64_t search_start, int64_t search_end, size_t len, size_t alignment, int memory_type, int64_t *phys_addr_out)` (AnyPS5 `include/Api.hpp:208`; Kyty `Memory.h:23`).
- **PS5**: reserves `len` bytes of direct (physical) memory at an offset in [search_start,
  search_end) aligned to `alignment`, tags it with `memory_type`, and returns the offset. No
  virtual mapping is made. AnyPS5 clamps the end to the direct size and searches first fit; the
  backing is created at allocation (`Export.cpp:238-244`, `MemoryPool.cpp:60-85`, `:233-245`).
  Kyty: bump allocation (`Memory.cpp:587-618`, `:141-183`).
- **Errors**: EINVAL for search_start < 0, search_end <= search_start, len 0 or not a 16 KiB
  multiple, null output, alignment not 0 and not a 16 KiB multiple (AnyPS5 `Export.cpp:239-242`;
  Kyty checks the first four only, `Memory.cpp:600-603`). EAGAIN when no range fits (AnyPS5
  `MemoryPool.cpp:84`; Kyty `Memory.cpp:609`). ENOMEM if the host allocation fails (AnyPS5
  `MemoryPool.cpp:319-320`).
- **Ariel**: same first-fit search over Ariel's offset table (16 KiB pages). On success create one
  amdgpu BO of `len` bytes (domain from `memory_type`, see open questions in memory-model.md, "Memory type") and record
  {offset, len, type, BO}. No CPU or GPU mapping yet. A BO creation failure answers ENOMEM.
  Since 2026-11-23 the heap of each BO is chosen by count, because the kernel refuses no creation
  (`sdk/PROPOSAL-direct-memory-placement.md`, amendment 1A; linux v6.18.62 `amdgpu_kms.c:803-834`,
  `amdgpu_gtt_mgr.c:128-131`, `amdgpu_gem.c:474-483`): before each BO (an allocation is a run of
  BOs of at most 512 MiB) `AMDGPU_INFO_MEMORY` is read; GTT while `gtt.heap_usage` + the BO <=
  `gtt.usable_heap_size` - the flexible budget; else VRAM while `vram.heap_usage` + the BO <=
  `vram.usable_heap_size` (and `cpu_accessible_vram` likewise); else ENOMEM with a line naming
  both heaps, no BO made and no offset answered. The figures are the device's (other processes
  count) and are read at each call, so released memory is room again. ENOMEM also when the query
  fails. `test_kmem` case 8.
- **Sources**: AnyPS5 `core/libs/prx/libkernel/DirectMemory/Export.cpp:238`, `MemoryPool.cpp:60`;
  Kyty `source/emulator/src/Kernel/Memory.cpp:587`, `source/emulator/src/Libs/LibKernel.cpp:526`.
- **Open**: which amdgpu domain (VRAM or GTT) and flags each `memory_type` value means; the sources
  give no names or semantics for the values. Ariel's rule meanwhile
  (`sdk/PROPOSAL-direct-memory-placement.md` A, 2026-11-08): every type in CPU-cached GTT, VRAM
  when GTT has no room by Ariel's count (the paragraph above), a display buffer's piece moved to
  VRAM at its registration when VRAM has room; the CPU reads
  VRAM at 107 MB/s and GTT at 13,607 (`docs/BOARD-FACTS.md`). Whether to create the BO at allocation (AnyPS5's model,
  commits memory up front) or lazily; a board test should measure a large allocation's cost.

### sceKernelAllocateMainDirectMemory

- **Signature**: `int sceKernelAllocateMainDirectMemory(size_t len, size_t alignment, int memory_type, int64_t *phys_addr_out)` (AnyPS5 `Api.hpp:209`; Kyty `Memory.h:25`).
- **PS5**: AllocateDirectMemory over the whole pool, [0, direct size) (AnyPS5
  `Export.cpp:246-248`); Kyty over [0, UINT64_MAX) (`Memory.cpp:620-648`).
- **Errors**: as AllocateDirectMemory; tests confirm EINVAL for null output, len 0 and alignment
  0x2000 / page-1 / page+1, with the output left untouched (AnyPS5
  `core/libs/tests/GuestMemory.cpp:753`, `:770-773`).
- **Ariel**: call the Ariel AllocateDirectMemory with [0, direct size).
- **Sources**: AnyPS5 `Export.cpp:246`; Kyty `Memory.cpp:620`, `LibKernel.cpp:527`.

### sceKernelCheckedReleaseDirectMemory

- **Signature**: `int sceKernelCheckedReleaseDirectMemory(int64_t start, size_t len)` (AnyPS5 `Api.hpp:231`).
- **PS5**: like ReleaseDirectMemory, but only if every page of the range is allocated (and not
  being released by another thread); otherwise nothing is freed (AnyPS5 `Export.cpp:482-488`,
  `MemoryPool.cpp:91-102`).
- **Errors**: EINVAL for start < 0 or start / len not 16 KiB multiples; len 0 returns 0; ENOENT if
  any page in the range is free (AnyPS5 `Export.cpp:483-485`; tests `GuestMemory.cpp:554-566`).
  Not in Kyty.
- **Ariel**: check the range against the offset table, ENOENT on any gap, else the release path.
- **Sources**: AnyPS5 `Export.cpp:482`, `core/libs/tests/GuestMemory.cpp:554`.

### sceKernelDirectMemoryQuery

- **Signature**: `int sceKernelDirectMemoryQuery(int64_t offset, int flags, void *info, size_t info_size)`; info is `{int64_t start; int64_t end; int memory_type;}` (24 bytes with tail padding, computed from the fields) (AnyPS5 `Export.cpp:264-273`; Kyty `Memory.cpp:554-559`).
- **PS5**: returns the allocated block that contains `offset`; with flag 1 (`SCE_KERNEL_DMQ_FIND_NEXT`,
  AnyPS5 `Export.cpp:265`) the next block above it if none contains it (AnyPS5
  `MemoryPool.cpp:125-130`; Kyty `Memory.cpp:263-297`, any nonzero flag). AnyPS5's blocks split on
  partial release, so a block is a contiguous run with one type.
- **Errors**: EINVAL for null info, offset < 0, info_size < 24 (AnyPS5) or != 24 (Kyty,
  `Memory.cpp:561`); EACCES when nothing is found (both); EFAULT on a bad output pointer (AnyPS5).
  Tests: `GuestMemory.cpp:1009-1023`.
- **Ariel**: answer from the offset table.
- **Sources**: AnyPS5 `Export.cpp:264`; Kyty `Memory.cpp:544`, `LibKernel.cpp:532`.

### sceKernelGetDirectMemorySize

- **Signature**: `size_t sceKernelGetDirectMemorySize(void)` (AnyPS5 `Api.hpp:215`; Kyty `Memory.h:22`).
- **PS5**: the size of the direct-memory pool. AnyPS5 13824 MiB, or 12736 MiB minus the flexible
  size under its environment switch (`Export.cpp:226-234`, `:287-289`). Kyty 5376 MiB (PS4,
  `Memory.cpp:46`, `:537-542`).
- **Errors**: none.
- **Ariel**: return the pool size Ariel commits to. Titles size their heaps from it and pass it as a
  search end (AnyPS5's own tests do: `core/libs/tests/GuestAmpr.cpp:1045`), so it must be a size
  the board can actually back.
- **Sources**: AnyPS5 `DirectMemory.hpp:10-11`, `Export.cpp:226`; Kyty `Memory.cpp:46`.
- **Open**: the value. AnyPS5's PS5 figure (13824 MiB) cannot all be backed on a 16 GB board that
  also runs Linux; options: report it and fail late, or report what the board can give (VRAM + GTT
  limit read from the kernel at start). Needs a board measurement of the available GTT / VRAM.
- **Decided** (2026-11-24, `sdk/PROPOSAL-direct-memory-pool.md` S4): min(13,824 MiB, what the board backs);
  since 2026-12-05 rounded down to 512 MiB (13,824 = 27 x 512 MiB), so the end is a multiple of the same
  alignments as the console's: title F sizes an allocation from the largest free run rounded down to 4 MiB
  and aligns it to 4 MiB, which fits only when the end is aligned (`docs/DECISIONS.md`, 2026-12-05).

### sceKernelGetSanitizerMallocReplaceExternal

- **Signature**: `MallocReplace *sceKernelGetSanitizerMallocReplaceExternal(void)` (AnyPS5 `Api.hpp:754`).
- **PS5**: returns a table of allocator replacements for the sanitizer: `uint64_t size` then 13
  pointers (malloc_initialize, malloc_finalize, malloc, free, calloc, realloc, memalign,
  reallocalign, posix_memalign, malloc_stats, malloc_stats_fast, malloc_usable_size,
  aligned_alloc), size 0x70. Both sources return the same static table with every pointer null
  (AnyPS5 `core/libs/SceTypes.hpp:294-309`, `System/src/Sanitizer.cpp:14-17`, test
  `core/libs/tests/GuestSanitizerReplaceTables.cpp:20-22`; Kyty `LibKernel.cpp:52-68`, `:330-337`).
- **Errors**: none.
- **Ariel**: stub: one static zeroed table with `size` = 0x70.
- **Sources**: as above; Kyty `LibKernel.cpp:662`.

### sceKernelGetSanitizerNewReplaceExternal

- **Signature**: `NewReplace *sceKernelGetSanitizerNewReplaceExternal(void)` (AnyPS5 `Api.hpp:755`).
- **PS5**: as above for operator new / delete: `size` then 12 pointers (new_p, new_nothrow,
  new_array, new_array_nothrow, delete_p, delete_nothrow, delete_array, delete_array_nothrow,
  delete_with_size, delete_with_size_nothrow, delete_array_with_size,
  delete_array_with_size_nothrow), size 0x68, all null (AnyPS5 `SceTypes.hpp:311-324`,
  `Sanitizer.cpp:19-22`, test `GuestSanitizerReplaceTables.cpp:23-25`; Kyty `LibKernel.cpp:70-85`,
  `:339-346`).
- **Errors**: none.
- **Ariel**: stub: static zeroed table, `size` = 0x68.
- **Sources**: as above; Kyty `LibKernel.cpp:649`.

### sceKernelInternalMemoryGetModuleSegmentInfo

- **Signature**: `int32_t sceKernelInternalMemoryGetModuleSegmentInfo(InternalSegmentInfo *result)`; `InternalSegmentInfo` is `{uint64_t address; uint64_t size;}`, 0x10 bytes (AnyPS5 `Api.hpp:397`, `SceTypes.hpp:288-292`).
- **PS5**: AnyPS5 fills it with the first segment (address, size) of the first loaded image, the
  main program, through its `sceKernelGetLibkernelTextLocation` (`Module/src/ModuleInfo.cpp:619-646`;
  test `core/libs/tests/GuestModuleInfo.cpp:134-137`). A null pointer is treated as a host error
  (throws), not an SCE code. Not in Kyty.
- **Errors**: none returned in the sources.
- **Ariel**: the loader returns the executable's first `PT_LOAD` (address, size), as AnyPS5 does.
- **Sources**: AnyPS5 `ModuleInfo.cpp:638`.
- **Open**: the name says libkernel's text, which on the PS5 is a separate module; Ariel has no
  libkernel image, and AnyPS5's choice of the main program is its own. What `libc.prx` does with
  the answer is not in the sources; watch the first call in step 4.

### sceKernelIsAddressSanitizerEnabled

- **Signature**: `int sceKernelIsAddressSanitizerEnabled(void)` (AnyPS5 `Api.hpp:752`).
- **PS5**: AnyPS5 returns 0 (`System/src/Sanitizer.cpp:6-8`). Not in Kyty.
- **Ariel**: stub, return 0 (titles are release builds without ASan).

### sceKernelIsStack

- **Signature**: `int sceKernelIsStack(void *addr, void **start, void **end)` (AnyPS5 `Api.hpp:234`).
- **PS5** (AnyPS5 `Export.cpp:507-519`): if `addr` is inside a guest thread's stack, writes that
  stack's start and end; if it is mapped but not a stack, succeeds with start = end = null; null
  output pointers are skipped (test `core/libs/tests/GuestKernelIsStack.cpp:44-51`). Not in Kyty.
- **Errors**: EACCES if `addr` is neither a stack nor mapped (via VirtualQuery); EFAULT on a bad
  output pointer (test `GuestKernelIsStack.cpp:54-56`).
- **Ariel**: Ariel's thread table holds each title thread's stack (it creates them); the main
  thread's from `pthread_getattr_np`. Otherwise VirtualQuery decides between 0 / null and EACCES.
- **Sources**: AnyPS5 `Export.cpp:507`, `Pthread/src/Thread.cpp:517`.

