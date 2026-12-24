# libkernel spec: memory, mapping direct and flexible memory

Part of [libkernel spec: memory](memory.md).

### sceKernelMapDirectMemory

- **Signature**: `int sceKernelMapDirectMemory(void **addr, size_t len, int prot, int flags, int64_t direct_memory_start, size_t alignment)`; `*addr` is the hint in and the address out (AnyPS5 `Api.hpp:217`; Kyty `Memory.h:27`).
- **PS5** (AnyPS5 `Export.cpp:295-301`, `DirectMemory.cpp:1162-1200`): maps the allocated offset
  range at an address chosen as in the cross-cutting facts (fixed, hint, or first fit from
  0x200000000; alignment as given, 0 = 16 KiB). A fixed map without no-overwrite replaces what was
  there. The same offsets may be mapped again (aliases). The range leaves the flexible accounting
  if it overlapped it (`Export.cpp:299`). Kyty: flags 0 or 0x10, fixed needs an aligned address,
  one mapping per block (`Memory.cpp:691-779`).
- **Errors** (AnyPS5): EINVAL for undefined prot bits, len 0 or not 16 KiB multiple, offset < 0 or
  misaligned or beyond the pool, CPU execute requested (`Export.cpp:296`,
  `DirectMemory.cpp:1164-1168`); ENOMEM if any page of the offset range is not allocated
  (`:1171`) or fixed + no-overwrite hits a mapping (`:1175`). Unsupported flags, a null `addr` and
  bad alignment are host errors (throw, `DirectMemory.cpp:285-292`, `:937-940`, `:1103-1108`).
  Kyty: ENOMEM when no address, EBUSY when the block is already mapped (`Memory.cpp:753`, `:763`).
- **A fixed map over mappings** (since 2026-11-22, title D's start: a batch map, fixed, of a
  larger block over a small one it had mapped at the start of its reservation). AnyPS5 `6c1efc7`
  unmaps the range first and then maps (`DirectMemory.cpp:1144-1149` `ReplaceFixedOverlap` ->
  `UnmapRegistered`, called at `:1182`); with no-overwrite, a range holding a mapping is ENOMEM
  (`:1151-1155`); a hint is placed inside a reservation only while that part is still reserved
  (`:1157-1160`; a map erases the reservation under it, `:1196`). Ariel runs `sceKernelMunmap`'s
  own code on the range before the map (the GPU queue waited for first, outside the memory
  lock): the mappings in it leave the GPU VM and the host, their direct memory stays
  allocated; a direct or CPU-only flexible mapping reaching past the range is cut there ("Cuts"
  below); the reservations in the range stay, one the range covers exactly included (since S4a). A
  GPU-visible flexible mapping, a module's image or a reservation crossing the range's edge, or a
  range outside the arena, still stops the run by name. A fixed flexible map inside a reservation
  follows the same rule since S4a (2026-12-03; before, it left the covered record: two records over
  one range); outside a reservation a fixed flexible map over memory in use is still refused. A
  range's name goes with the mappings removed there. `system/test_kmem.c` cases 3 and 15
  (controls: the fake GPU VM's refusal; test_kmem_m18-m22).
- **Cuts** (since 2026-11-22, title D's allocator: it gives single 64 KiB pages of its 512 KiB
  mappings back, a fixed `sceKernelReserveVirtualRange` over the page and then
  `sceKernelCheckedReleaseDirectMemory` of its offsets). AnyPS5 `6c1efc7` keeps both sides of
  what it erases as mappings of their own (`DirectMemory.cpp:632-642` `EraseMappings`, used by
  the fixed reservation `:856-896`, by munmap `:1126-1142` and so by the fixed map), cuts its
  physical blocks the same way (`:644-651`, `MemoryPool.cpp:259-286`) and, on a release, the
  views of the released pages only (`:653-670`). Ariel: one rule for the fixed reservation,
  `sceKernelMunmap`, the fixed map and the release. A direct mapping's record is cut at the
  range's edge into two records (the upper one with a serial of its own, so
  `sceKernelVirtualQuery` reports two mappings); the host needs nothing (Linux splits the VMA
  when the part is replaced or unmapped); in the GPU VM the part leaves by `AMDGPU_VA_OP_CLEAR`
  (3, `include/uapi/drm/amdgpu_drm.h:873`), which removes a range and keeps a mapping's parts
  before and after it with their page-table entries (linux v6.18
  `drivers/gpu/drm/amd/amdgpu/amdgpu_vm.c:2002-2103` `amdgpu_vm_bo_clear_mappings`), where
  `AMDGPU_VA_OP_UNMAP` only matches a mapping by its start (`:1948-1986`). Seen on the board
  (kernel 6.18.62, 2026-11-22): title D's 12 cuts accepted, no kernel message. A released part
  of an allocation frees its offsets at once (first fit returns them, with a BO of their own);
  the board's memory behind it comes back when the last block of that allocation is released
  (the blocks share the allocation's BOs by a count; each release prints the bytes so held:
  320 KiB at title D's stop). Not cut: a flexible mapping (its userptr BO is whole) and a
  module's image (stopped by name). `system/test_kmem.c` case 5 (the fake GPU VM refuses an
  UNMAP of a part as its control; the code before stops the run at case 3d).
- **A CPU map from inside a BO is refused by the host** (seen 2026-11-22, title D: its second
  batch map, direct [0x10000, +0x10000) of a 3.5 GiB allocation, fixed in its reservation):
  `mmap` of the DRM fd answers EINVAL (errno 22, printed since that day) because
  `drm_gem_mmap` looks the offset up exactly, the map must start at the BO's first page (linux
  v6.18 `drivers/gpu/drm/drm_gem.c:1217`, `include/drm/drm_vma_manager.h:96-104`). Ariel then
  answered ENOMEM where the console maps, for every map of a block from an offset that is not a
  BO's start (the titles before mapped whole allocations or from a BO's start; title D went on
  through another path of its allocator, small blocks released page by page). **Done
  2026-11-22** (`bo_cpu_map`): such a part is mapped as the BO's head up to the part's end at
  an address the host picks (address space only), the part is moved to its place with `mremap`
  and the head before it unmapped. A move of the same size is allowed on these `VM_PFNMAP`
  mappings (`mm/mremap.c:1723` returns before the growth check at `:1736`), and TTM finds a
  fault's page from the moved VMA's own offset (`drivers/gpu/drm/ttm/ttm_bo_vm.c:212-213`).
  `mremap` replaces what is at the address, so a map that may not replace takes the range with
  `MAP_FIXED_NOREPLACE` first. The move of a display buffer's piece to VRAM remaps its views the
  same way. Seen on the board (kernel 6.18.62): title D's 243 direct maps, 192 of them from
  inside a BO of its 3.5 GiB allocation, all accepted, the title's allocator working in them
  (no fault), no kernel message. `system/test_kmem.c` case 6: the fake's fd refuses an offset
  inside a BO as the board does (the control), the bytes of the part, a write through it, the
  three placements (picked, fixed in a reservation, fixed at a free address), no-overwrite; the
  code before fails 12 of its checks.
- **Ariel**: choose the address (fixed: `MAP_FIXED` or `MAP_FIXED_NOREPLACE` per 0x80; otherwise
  Ariel's arena search), then for each BO the offset range covers: `mmap` the BO's mmap offset
  plus the offset within it at that address (protection translated), and map the same address in
  the GPU VM (`amdgpu_bo_va_op`, offset within the BO, readable / writeable from the GPU bits).
  Record the mapping {va, len, offset, prot}. An alias is simply a second CPU mmap and a second GPU
  VA mapping of the same BO.
- **Sources**: AnyPS5 `Export.cpp:295`, `DirectMemory.cpp:1162`; Kyty `Memory.cpp:691`,
  `LibKernel.cpp:528`.
- **Open**: whether the GPU mapping should exist when prot has no GPU bits (AnyPS5 only registers
  one with `prot & 0x30`); mapping always is simpler and harmless. A map spanning two allocations
  needs two BOs back to back; check that case on the board.

### sceKernelMapNamedDirectMemory

- **Signature**: as MapDirectMemory plus `const char *name` (AnyPS5 `Api.hpp:220`; Kyty `Memory.h:28`, with `off_t` for the offset).
- **PS5**: MapDirectMemory, then SetVirtualRangeName if `name` is not null (AnyPS5
  `Export.cpp:317-323`). Kyty ignores the name (`Memory.cpp:781-789`).
- **Errors**: as MapDirectMemory; a null name is not an error.
- **Ariel**: Ariel MapDirectMemory, then the range-name table.
- **Sources**: AnyPS5 `Export.cpp:317`; Kyty `Memory.cpp:781`, `LibKernel.cpp:529`.

### sceKernelMapNamedFlexibleMemory

- **Signature**: `int32_t sceKernelMapNamedFlexibleMemory(void **addr_in_out, size_t len, int prot, int flags, const char *name)` (AnyPS5 `Api.hpp:221`; Kyty `Memory.h:19`).
- **PS5**: maps zeroed, process-private memory from the flexible budget at an address chosen as for
  direct maps, and names it (AnyPS5 `Export.cpp:144-173`, `:325-330`, `DirectMemory.cpp:1202-1229`).
  The budget is the configured flexible size minus the loaded images' segment bytes minus live
  flexible mappings; a fixed map over existing flexible memory reuses that budget
  (`Export.cpp:148-162`). With GPU bits in prot the mapping is GPU-visible in both sources (see
  cross-cutting facts). Kyty: flags must be 0, prot one of 0-7, 0x32, 0x33 (`Memory.cpp:421-485`).
- **Errors**: EINVAL for undefined prot bits or len 0 / not a 16 KiB multiple (AnyPS5
  `Export.cpp:326`, `DirectMemory.cpp:1233`, test `GuestMemory.cpp:313`); ENOMEM when over budget
  (`Export.cpp:162-164`) or fixed + no-overwrite hits a mapping (`GuestMemory.cpp:192`). Kyty ENOMEM
  (`Memory.cpp:459`, `:471`).
- **Ariel**: check the budget (param.json `kernel.flexibleMemorySize`, default 448 MiB, both
  sources), anonymous private `mmap` at the chosen address, name the range. If prot has GPU bits,
  also register it as a userptr BO mapped at the same GPU address (step 1's userptr kind); otherwise
  CPU only.
- **Sources**: AnyPS5 `Export.cpp:325`; Kyty `Memory.cpp:421`, `LibKernel.cpp:522`.
- **Open**: the proposal's working assumption was "flexible = CPU only"; the sources contradict it
  for GPU prot bits, so Ariel follows the sources.

### sceKernelMapNamedFlexibleMemoryInternal

- **Signature**: as MapNamedFlexibleMemory (AnyPS5 `Api.hpp:222`).
- **PS5**: clears flag 0x8000 and calls MapNamedFlexibleMemory (AnyPS5 `Export.cpp:332-335`); the
  memory counts against the same budget; an unknown flag such as 0x20000 is rejected (tests
  `GuestMemory.cpp:350-365`). The meaning of 0x8000 is not in the sources. Not in Kyty.
- **Errors**: as MapNamedFlexibleMemory.
- **Ariel**: the same, after clearing 0x8000.


## Title F (2026-12-02, `kernel_direct.c`)

Title F's call sites below were read statically from its eboot (one call each). Title F's procparam declares SDK
9.59 (`0x09590001`), the SDK generation whose `libc.prx` heap passes flag 0x8000 (below).

### sceKernelMapFlexibleMemory

- **NID** `IWIBBdTHit4` (Kyty 4733b7e `LibKernel.cpp:523`; shadPS4 4788f0b `aerolib.inl`), hash
  confirmed by `check_nids.py`. `int sceKernelMapFlexibleMemory(void **addr_in_out, size_t len, int
  prot, int flags)`.
- **PS5 (sources)**: the unnamed form of MapNamedFlexibleMemory. AnyPS5 1891347
  `DirectMemory/Export.cpp:419-426`: EINVAL for undefined prot bits or a refused single flag
  (`:68-92`: each single flag 0x1 ... 0x100000 except 0x10, 0x80 and 0x8000), then flag 0x8000 cleared and the
  same flexible map without a name. Kyty `Memory.cpp:487-490` and shadPS4 `memory.cpp:350-352` call
  their named map (with the name `""` and `"anon"`).
- **Measured** (AnyPS5 `docs/dev/debt/libkernel.md:122`, a PS5 13.60 payload process): this function
  was tried with one flag at a time, 0x1 up to 0x100000, leaving out 0x10. It took 0x80; all the
  others, 0x8000 among them, were EINVAL. AnyPS5 still accepts 0x8000 because a retail title
  (PPSA22520, an SDK 9 `libc.prx` heap) passes it with read/write protection and uses the mapping.
- **Ariel**: `map_flexible(addr, len, prot, flags & ~0x8000, NULL)`, the named map's own path:
  the same budget, placement, prot, length and flag checks (0x10, 0x80 and 0x400000 accepted,
  every other bit EINVAL), no name. 0x8000 follows the title's evidence, not the payload's.
- **Title F's call**: one, va 0x65fde01 (returns to 0x65fde06), main thread, 3.96 s into the first
  run (the run's stop, `private/games/titleF-logs/run-20261202-first.log`): `*addr` 0 in, len
  0x40000, prot 3, flags 0. A negative result returns 1 (failure) to its caller; otherwise the
  block becomes a `sceLibcMspaceCreate` heap of 0x40000 bytes (0x65fde21).
- **Test**: `test_kmem` case 13 (in a child): a 0x10000 map placed, zeroed, charged 0x10000; 0x8000
  accepted; GPU prot 0x33 mapped on the GPU; flag 0x1, flag 0x20, prot 0x8, length 0x1000 EINVAL.
  Control: the named map called with 0x8000 kept, 1 fault (the 0x8000 map).
- **Open**: the payload/title difference for 0x8000 (title F passes flags 0).

### sceKernelReleaseFlexibleMemory

- **NID** `teiItL2boFw` (shadPS4 4788f0b `aerolib.inl`). `int sceKernelReleaseFlexibleMemory(void
  *addr, size_t len)`.
- **PS5 (measured)**, AnyPS5 `docs/dev/debt/libkernel.md:88`, a PS5 13.60: releasing does not unmap.
  Half a second after the call, 64 MiB could still be read and had kept their data and protection,
  and mapping there at a fixed address without overwriting was ENOMEM. The measurement says nothing
  about the flexible budget, which a payload process does not have.
- **Sources**: AnyPS5 `Export.cpp:486-491`: EINVAL for a null or unaligned address, an unaligned
  length or a range past the top; length 0 answers 0; otherwise the bytes leave its flexible
  ranges (back to the budget) and the pages stay committed. shadPS4 `memory.cpp:913-935`: EINVAL for
  length 0 as well, then the host is told the pages may be discarded (MEM_RESET on Windows, `madvise(MADV_FREE)` elsewhere).
- **Ariel**: AnyPS5's EINVAL cases (0x80020016); the pages are left as they are. The bytes stay
  charged to the budget until the range is unmapped: giving them back needs per-mapping state in the
  table the title-e track is rewriting, and the console's figure is unmeasured anyway. Instead, the
  first release of a nonzero length marks the process, and a later flexible map that would go over
  the budget **stops by name** rather than answer an ENOMEM the console might not give. **Length 0
  stops by name**: AnyPS5 answers 0, shadPS4 EINVAL, nothing measured.
- **Title F's call**: one, va 0x66357ff, in the destructor (0x66357e0) of one global object at
  0xfe86dc8 that a static initializer zeroes and registers with `__cxa_atexit` (0x6635860): at
  exit, when the object's pointer is non-null and its byte at +0x10 is set, it releases (pointer,
  the length at +8); the result is ignored and the pointer cleared. No other code was found to
  write the object by a rip-relative reference or a relocation, so where the length comes from,
  and whether it can be 0, is open.
- **Test**: `test_kmem` case 13: release 0 with the bytes, readable mapping and budget unchanged;
  a fixed no-overwrite map over the range ENOMEM; null, unaligned address, unaligned length, past
  the top EINVAL; over the budget before any release ENOMEM, after one the named stop (exit 7);
  length 0 the named stop. Control: a release that unmaps the range (Ariel's checks, then
  `sceKernelMunmap`), 5 faults (not mapped, bytes, budget, the no-overwrite map, no stop).
- **Open**: what the console does to the budget (decides whether the stop can become ENOMEM or a
  real give-back); whether released pages may later lose their contents on a title process.
  Meanwhile sceKernelAvailableFlexibleMemorySize keeps counting released bytes as used (AnyPS5
  gives them back); the release does not check that the range is a flexible mapping (neither
  does AnyPS5). Title F releases once, in a destructor run at exit (va 0x66357ff).
