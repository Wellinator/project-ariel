# libkernel spec: memory, the model, cross-cutting facts and summary

Part of [libkernel spec: memory](memory.md).

## Cross-cutting facts

- **Error codes.** A libkernel `sceKernel*` error is `0x80020000 | errno`, with the FreeBSD errno
  number (AnyPS5 `core/libs/prx/libkernel/KernelErrors.hpp:4-6`; Kyty
  `source/emulator/include/Emulator/Libs/Errno.h:197-232`, e.g. `KERNEL_ERROR_EINVAL` 0x80020016,
  `ENOMEM` 0x8002000C, `EACCES` 0x8002000D, `EAGAIN` 0x80020023). Codes used in this group:
  EPERM 0x80020001, ENOENT 0x80020002, ENOMEM 0x8002000C, EACCES 0x8002000D, EFAULT 0x8002000E,
  EBUSY 0x80020010, EINVAL 0x80020016, EAGAIN 0x80020023 (AnyPS5 `KernelErrors.hpp:8-42`).
  Success is 0. Linux errno numbers differ (EAGAIN is 35 on FreeBSD), so Ariel translates host
  errno by name, never by number.
- **Calling convention.** Every export is SysV x86-64 (AnyPS5 `APS5_VABI`, Kyty `KYTY_SYSV_ABI`),
  the native ABI of `ariel-run`: no thunk.
- **Export names.** AnyPS5 exports some functions with a `_nid_postfix` suffix that its NID
  tooling strips (e.g. `sceKernelMlock_nid_postfix`, `DirectMemory/Export.cpp:879`;
  `core/libs/nid/tests/test_elf_duplicates.py:41`). The NIDs below are resolved by hash in
  `functions.json`.
- **PS5 page = 16 KiB.** `PS5_PAGE_SIZE` 0x4000 (AnyPS5 `DirectMemory/DirectMemory.hpp:12`).
  Lengths and physical offsets must be multiples of it; an alignment of 0 means 16 KiB, otherwise a
  power of two of at least 16 KiB (AnyPS5 `DirectMemory/DirectMemory.cpp:285-292`). Linux pages are
  4 KiB, so Ariel enforces the 16 KiB grain itself.
- **Direct memory is a physical-offset space.** Allocation returns an offset ("phys addr") in a
  pool; mapping places a CPU view of `[offset, offset+len)` at a virtual address. One offset range
  may be mapped more than once (aliases: AnyPS5
  `core/libs/prx/libSceAgcDriver/tests/execution/GuestMemoryLifetime.cpp:206-207`,
  `core/libs/prx/libSceAgcDriver/tests/Recorder.cpp:3642`). Kyty allows only one mapping per
  allocated block (`Memory.cpp:220-223`, `Memory.cpp:756-763`, EBUSY).
- **Pool sizes.** AnyPS5: `DIRECT_MEMORY_SIZE` 13824 MiB (0x360000000), `GAME_MEMORY_SIZE`
  12736 MiB (`DirectMemory.hpp:10-11`); with an environment switch the direct size becomes
  `GAME_MEMORY_SIZE - flexible` (`Export.cpp:226-234`). Flexible budget: `kernel.flexibleMemorySize`
  from `/app0/sce_sys/param.json`, default 448 MiB (`Export.cpp:48-59`); the loaded images' segment
  bytes count against it (`Export.cpp:144-173`). Kyty (PS4): direct 5376 MiB (`Memory.cpp:46`),
  flexible 448 MiB (`Memory.cpp:80`).
- **Protection bits** (no source names them all). Defined mask 0x3F7; any other bit is EINVAL
  (AnyPS5 `Export.cpp:61-63`). Bit 1 CPU read, 2 CPU write, 4 CPU execute (`DirectMemory.cpp:303-313`,
  `:222`); 0x10 GPU read (`Apr/src/Apr.cpp:418`), 0x30 GPU read/write (`DirectMemory.cpp:221`).
  To the host AnyPS5 maps any of 0x113 to read, any of 0x222 to read+write, 4 to read+execute
  (`DirectMemory.cpp:303-313`); the names of 0x100 / 0x200 are not in the sources. Kyty accepts
  0x32 / 0x33 as CPU read/write plus GPU read/write (`Memory.cpp:443-447`, `:715-719`).
- **Map flags.** 0x10 fixed, 0x80 no-overwrite (with fixed: fail with ENOMEM instead of replacing),
  0x400000 no-coalesce; any other flag is rejected as unsupported (AnyPS5
  `DirectMemory.cpp:928-940`; ENOMEM case `core/libs/tests/GuestMemory.cpp:192`). Kyty accepts only
  0 or 0x10 for direct maps and only 0 for flexible maps (`Memory.cpp:698`, `:428`).
- **How addresses are chosen** (AnyPS5's guest arena, `core/libs/prx/libc/src/GuestArena.cpp`):
  the application area is [0x10000, 0xFC00000000) with a system hole
  [0x7FFFFC000, 0x1000000000) (`:54-58`, `:217`). With no address given, the search is first fit
  upward from 0x200000000 (`DefaultAllocationStart`, `:50`, `:376-391`); with a hint and no fixed
  flag, at or above the hint, then from the start if nothing fits (`:96-101`; test
  `core/libs/tests/GuestMemory.cpp:188-189`); a hint that falls inside a reserved range turns into a
  fixed map (`DirectMemory.cpp:1157-1160`). Kyty places with the host allocator (Windows
  `VirtualAlloc`, `source/lib/Core/src/VirtualMemory.cpp:287-300`): no PS5 layout.
- **How physical offsets are chosen.** AnyPS5: first fit from `search_start` rounded up to the
  alignment, skipping used 16 KiB pages, below `min(search_end, DirectMemorySize())`; no room is
  EAGAIN (`DirectMemory/MemoryPool.cpp:60-85`, `Export.cpp:243`). Kyty: a bump allocator after the
  highest allocated end (`Memory.cpp:151-180`).
- **Memory type.** An int stored per allocated block and reported by the queries; neither source
  interprets it (AnyPS5 `MemoryPool.cpp:233-234`; Kyty `Memory.cpp:174`). The names of its values
  are not in the sources.
- **GPU visibility.** Both sources make any mapping, direct or flexible, GPU-visible when its
  protection has the GPU bits: AnyPS5 registers a GPU mapping when `prot & 0x30`
  (`DirectMemory.cpp:1188-1189` direct, `:1218-1219` anonymous / flexible); Kyty sets a GPU range for
  prot 0x32 / 0x33 on flexible (`Memory.cpp:443-447`, `:474-477`) and direct
  (`Memory.cpp:715-719`, `:766-769`) maps. So flexible memory is not CPU-only in the sources.

**Ariel model (option 4A).** One table of direct-memory blocks (offset, length, type, the amdgpu BO
that backs it) and one of virtual mappings (65,536 entries each, Ariel's bound, not a console limit:
the sources keep them in containers that grow, AnyPS5 `DirectMemory.cpp:546-552`, Kyty
`Memory.cpp:59, 91`. Title B keeps more than 1,024 small allocations live and maps about 3,100 views
in its first 50 s, `20261109-162840-system`; with 1,024 its allocator failed. Title D filled 16,384
mapping records, 64 KiB and 16 KiB pieces of 1,788 MiB, with 16,075 allocations live, 2026-11-23, and
dereferenced null after the `ENOMEM`. A direct record is one host mapping, so the host's
`vm.max_map_count`, 65,530 on the board, is reached before the table of mappings fills; a full
table and a host refusal are each printed by name). Allocation creates the BO; a map places it with
`MAP_FIXED_NOREPLACE` at the chosen address for the CPU (the BO's mmap offset plus the offset
within it) and maps the same address in the GPU VM (`amdgpu_bo_va_op`, reserved first in libdrm's
VA manager), exactly as `same_va` did in `tests/loader/README/steps-1-3.md` step 1 (`20261107-131942-part3`).
Addresses follow AnyPS5's arena model (first fit from 0x200000000, below 0xFC00000000, hole at
[0x7FFFFC000, 0x1000000000)); that range is free in a PIE `ariel-run` and inside the kernel's
allowed VA range ([64 KiB, 0x800000000000), step 1). Flexible memory is anonymous `mmap`; when a
title maps it with GPU bits, Ariel registers it as a userptr BO at the same address (the form
step 1 used for the ELF segments).

## Summary

| Function | Library | Used by | Class | Ariel on Linux (one line) |
|---|---|---|---|---|
| sceKernelAllocateDirectMemory | libkernel | A, B (exe) | ariel | First-fit offset in the pool, create the backing amdgpu BO |
| sceKernelAllocateMainDirectMemory | libkernel | A (exe) | ariel | Allocate over [0, direct size) |
| sceKernelCheckedReleaseDirectMemory | libkernel | A, B (exe) | ariel | ENOENT unless every page allocated, then release as below |
| sceKernelDirectMemoryQuery | libkernel | A (exe) | adapt | Look up Ariel's block table, write {start, end, type} |
| sceKernelGetDirectMemorySize | libkernel | A, B (exe) | ariel | The pool size Ariel commits to (value open, see section) |
| sceKernelGetSanitizerMallocReplaceExternal | libkernel | A, B (libc.prx) | stub | Pointer to a static table, size 0x70, all entries null |
| sceKernelGetSanitizerNewReplaceExternal | libkernel | A, B (libc.prx) | stub | Pointer to a static table, size 0x68, all entries null |
| sceKernelInternalMemoryGetModuleSegmentInfo | libkernel | A, B (libc.prx) | ariel | {address, size} of a module's first segment from the loader |
| sceKernelIsAddressSanitizerEnabled | libkernel | A, B (libc.prx) | stub | Return 0 |
| sceKernelIsStack | libkernel | A (exe) | adapt | Thread stack bounds from Ariel's thread table / `pthread_getattr_np` |
| sceKernelMapDirectMemory | libkernel | A, B (exe) | ariel | CPU mmap of the BO + GPU VA map at the same address |
| sceKernelMapNamedDirectMemory | libkernel | A (exe) | ariel | As MapDirectMemory, then name the range |
| sceKernelMapNamedFlexibleMemory | libkernel | B (libc.prx) | adapt | Anonymous mmap within the flexible budget, name it; userptr BO if GPU bits |
| sceKernelMapNamedFlexibleMemoryInternal | libkernel | A (libc.prx) | adapt | Clear flag 0x8000, then MapNamedFlexibleMemory |
| sceKernelMlock | libkernel | A, B (libc.prx) | host | `mlock` on the 16 KiB-rounded range, errno translated |
| sceKernelMprotect | libkernel | A, B (exe) | adapt | `mprotect` with the bit translation; record GPU bits |
| sceKernelMunmap | libkernel | A, B (exe, libc.prx) | ariel | `munmap` + GPU VA unmap of direct pieces; BO stays until released |
| sceKernelReleaseDirectMemory | libkernel | A (exe) | ariel | Unmap every view of the range, free the offsets, drop the BO when empty |
| sceKernelReserveVirtualRange | libkernel | A (exe) | ariel | `PROT_NONE` mmap + reserve the same GPU VA in libdrm |
| sceKernelSetVirtualRangeName | libkernel | A (exe) | adapt | Range-name table (31 chars) used by VirtualQuery |
| sceKernelVirtualQuery | libkernel | A (exe) | adapt | Fill the 72-byte info from Ariel's tables, else `/proc/self/maps` |

