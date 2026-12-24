# libkernel spec: memory, protection, unmapping, release, reserved ranges and queries

Part of [libkernel spec: memory](memory.md).

### sceKernelMlock

- **Signature**: `int sceKernelMlock(void *addr, uint64_t len)` (AnyPS5 `Api.hpp:245`, as `sceKernelMlock_nid_postfix`).
- **PS5** (AnyPS5 `Export.cpp:879-885`, `:811-849`): rounds the range out to 16 KiB pages, a zero
  span succeeds, locks the host pages; on ENOMEM / EPERM / EAGAIN raises the soft
  `RLIMIT_MEMLOCK` to the hard limit once and retries. Not in Kyty.
- **Errors**: EINVAL on address overflow; ENOMEM, EPERM, EAGAIN from the host (`Export.cpp:844-846`).
- **Ariel**: host `mlock` with the same rounding and retry, errno translated by name. BO-backed
  ranges are already resident, so a failure there may be answered 0 (open).
- **Sources**: AnyPS5 `Export.cpp:879`.
- **Open**: board default `RLIMIT_MEMLOCK` (8 MiB is a common Linux default, not checked); does
  `mlock` on a BO mmap succeed on amdgpu? Board test.

### sceKernelMprotect

- **Signature**: `int sceKernelMprotect(const void *addr, size_t len, int prot)` (AnyPS5 `Api.hpp:224`; Kyty `Memory.h:33`).
- **PS5**: changes protection of a mapped range, rounded out to 16 KiB pages; len 0 succeeds;
  bits outside 0x3F7 are dropped (AnyPS5 `Export.cpp:337-341`, `DirectMemory.cpp:1484-1585`); the
  GPU visibility follows the GPU bits (`:1574`). Kyty accepts only 0x11 (read + GPU read) and 0x12
  (read/write + GPU read) (`Memory.cpp:843-881`).
- **Errors**: the AnyPS5 path reports bad ranges as host errors (throws, `DirectMemory.cpp:1489`);
  no SCE code in the sources for an unmapped range when called through this export.
- **Ariel**: host `mprotect` with the translation of the cross-cutting facts; record the new prot
  for VirtualQuery. GPU bits: keep the GPU mapping (removing it would need a VA remap); log changes.
- **Sources**: AnyPS5 `Export.cpp:337`; Kyty `Memory.cpp:843`, `LibKernel.cpp:534`.
- **Open**: whether a title relies on GPU write protection; nothing in the sources enforces it on
  a real GPU.
- **Implemented (2026-11-07, `kernel_direct.c`)**: as above; the range is rounded to 16 KiB when the
  rounded range lies inside Ariel's own mappings, else to the host page (a module image or a thread
  stack must not have its neighbours changed); the record is updated for mappings wholly inside; a
  range the host refuses is EINVAL. First use (title A, `20261107-174200-system`): two calls on a
  loaded module's image with GPU read bits (0x12, 0x11), so module images will need a GPU mapping.

### sceKernelMunmap

- **Signature**: `int sceKernelMunmap(uint64_t vaddr, size_t len)` (AnyPS5 `Api.hpp:225`; Kyty `Memory.h:21`).
- **PS5**: removes every mapping (direct, flexible, reservation) in the range; a range with no
  mapping succeeds; flexible bytes return to the budget; mlocked ranges are forgotten; direct
  memory stays allocated (AnyPS5 `Export.cpp:343-350`, `DirectMemory.cpp:1615-1622`). Kyty needs the
  exact (vaddr, len) of one mapping and frees its GPU range (`Memory.cpp:492-535`).
- **Errors**: EINVAL for a null address or len 0 / not a 16 KiB multiple (AnyPS5
  `DirectMemory.cpp:1617`; Kyty EINVAL for len 0, `Memory.cpp:502-505`).
- **Ariel**: for each recorded mapping piece in the range: GPU VA unmap of the direct / userptr
  pieces (no wait for the GPU since 2026-12-07, unlike Kyty's `Memory.cpp:523-527`: an unmap of a
  range queued work still names stops by name; see below), then `munmap` (or re-reserve as
  `PROT_NONE` if the piece lies in a reserved range, open), update the tables. The BO is kept until
  its offsets are released.
- **Sources**: AnyPS5 `Export.cpp:343`; Kyty `Memory.cpp:492`, `LibKernel.cpp:524`.
- **Open**: what the PS5 does to a reservation that an unmap crosses (back to reserved or freed);
  the sources do not say.
- **Implemented 2026-11-08** (`system/libs/kernel_direct.c`): title A's `eboot.bin+0x1b18485` calls
  it after its menu loads (`20261108-141512-system-kms`). Mappings and reservations wholly inside
  the range go (direct views leave the GPU VM, flexible ones free their userptr BO and budget,
  reservations free their GPU VA); the host range is unmapped, or reserved again `PROT_NONE` when a
  larger reservation holds it. Until 2026-12-07 the title's queued GPU buffers were carried out first
  (up to 2 s); since then there is no wait (`sdk/PROPOSAL-vm-unmap-sync/proposal.md` Amendment 1, A1:
  the pool and the quarantine keep the memory safe), and an unmap of a range that queued work still
  names (a CPU-carried wait's label, the factor ring) stops by name (B1; since 2026-12-09 also a
  `sceKernelReleaseDirectMemory` of such a view's pages and a fixed reservation over such a range). A
  direct mapping reaching past the range is cut there (since 2026-11-22, "Cuts" in memory-map.md under
  sceKernelMapDirectMemory); a flexible mapping, a module's image or a reservation crossing the
  range's edge, or a range outside the arena, stops the run.
  `test_direct` (board, gfx-ok, now 34 checks): the EINVAL cases, a view and its reservation gone
  together, the host range gone, the direct memory still allocated, an empty range; control: the
  range expected still `rw-s` is seen as wrong (`20261108-143147-system`).

### sceKernelReleaseDirectMemory

- **Signature**: `int sceKernelReleaseDirectMemory(int64_t start, size_t len)` (AnyPS5 `Api.hpp:228`; Kyty `Memory.h:26`).
- **PS5**: frees the allocated pages in the offset range (free pages inside it are skipped) and
  unmaps every virtual view of them first; part of a block may be released (AnyPS5
  `Export.cpp:108-116`, `:367-375`, `MemoryPool.cpp:259-286`; tests `GuestMemory.cpp:542-552`). Kyty
  needs the exact (start, len) of one block (`Memory.cpp:185-209`, `:650-689`).
- **Errors**: EINVAL for start < 0, len 0, misaligned, or beyond the pool (AnyPS5
  `Export.cpp:368-371`); releasing free memory returns 0.
- **Ariel**: unmap every CPU and GPU view of the range, mark the offsets free, destroy a BO once
  none of its offsets is allocated.
- **Sources**: AnyPS5 `Export.cpp:367`; Kyty `Memory.cpp:650`, `LibKernel.cpp:530`.
- **Ariel (done 2026-11-07, `kernel_direct.c`)**: whole allocations only: every view of the
  allocation leaves the GPU VM and the host (back to `PROT_NONE` inside a reservation), its BOs are
  freed and its offsets come back (first fit returns them). A range covering part of an allocation
  stops the run. The checked call answers ENOENT (0x80020002) when the blocks do not cover the
  range, len 0 -> 0; the plain one len 0 -> EINVAL. Board test `direct` (23 checks): ENOENT for a
  range with a free page and nothing freed, the release, the offsets free (DirectMemoryQuery
  EACCES), the view gone, the same offsets allocated again. Title A releases whole 1 MiB blocks.
- **Locking** (2026-11-07): one recursive lock over every table of `kernel_direct.c` (blocks,
  mappings, reservations, names, the flexible budget), taken by each public call: two of title A's
  threads allocating at once gave a block wrong bounds (`20261107-200635-system`).
- **Partial release (done 2026-11-22)**: a range covering part of an allocation no longer stops
  the run: the block is cut at the range's ends, the part inside goes with the views of its pages
  only, the rest keeps its bytes and its views ("Cuts" in memory-map.md under sceKernelMapDirectMemory;
  `system/test_kmem.c` cases 5c and 5d).
- **Open**: a partial release cannot shrink an amdgpu BO; the memory comes back only when the last
  block of the allocation is released (the bytes so held are printed at each release). Title D's
  pattern (2026-11-22): 64 KiB pages out of 512 KiB allocations, 320 KiB held at its stop, so at
  most one allocation's size per allocation touched. Alternative if a title releases pages of a
  large allocation and never the rest: back allocations with fixed-size chunk BOs.
- **Queued GPU work** (since 2026-12-09): no wait; a view of the released pages whose VA holds what
  the title's queued GPU work still names (a CPU-carried wait's label, the factor ring) stops by
  name before anything changes (B1, `sdk/PROPOSAL-vm-unmap-sync/proposal.md` Amendment 1).

### sceKernelReserveVirtualRange

- **Signature**: `int sceKernelReserveVirtualRange(void **addr, size_t len, int flags, size_t alignment)` (AnyPS5 `Api.hpp:229`).
- **PS5** (AnyPS5 `Export.cpp:377-381`, `DirectMemory.cpp:1624-1651`): reserves address space
  without memory (no access), placed like a map (fixed only when the address is given and flag 0x10
  is set; 0x400000 kept). Later maps with a hint inside the reservation land there as fixed
  (`DirectMemory.cpp:1157-1160`). Not in Kyty.
- **Errors**: EINVAL for len 0 / not a 16 KiB multiple (`:1626`); a fixed range already in use with
  no-overwrite (0x80) is refused (`RequireAvailable`).
- **Over memory in use** (fixed, without 0x80): the mappings in the range are replaced by the
  reservation, as FreeBSD's `MAP_FIXED` replaces what it covers (AnyPS5 `DirectMemory.cpp:1628-1635`,
  `RemapFixedIntoRegistered`); direct memory stays allocated. Title A's heap does this to give back
  a block's pages before releasing its direct memory (`20261107-195901-system`: a 64 KiB block
  reserved over, then `sceKernelCheckedReleaseDirectMemory`).
- **Ariel**: `mmap(PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE)` at the chosen address,
  and reserve the same range in libdrm's VA manager so the SDK's own heaps never take it (as step 1
  reserved its addresses). Record it for VirtualQuery and hint placement. Over memory in use: the
  mappings wholly inside the range leave the GPU VM and the host (`MAP_FIXED` `PROT_NONE`), a
  flexible one's bytes return to the budget, the BOs are kept; a reservation that already holds the
  range is kept, else one is recorded. A direct mapping reaching past the range is cut there and
  its rest stays mapped (since 2026-11-22, "Cuts" in memory-map.md under sceKernelMapDirectMemory). A flexible
  mapping, a module's image or a reservation crossing the range's edge, or a range outside the
  arena, stops the run (not supported yet). The GPU is not waited for; a range holding what the
  title's queued GPU work still names stops by name, as sceKernelMunmap does (B1, since 2026-12-09).
- **Test** (board, `tests/plans/system.tests` `direct`, `system/test_direct.c`, 13 checks): a 1 MiB
  direct mapping inside a reservation, a pattern written, the fixed reservation over it: VirtualQuery
  reports a reservation, the host range reads `---p`; mapped again, the pattern is intact (the
  direct memory kept). Control: with 0x80 the same call must be refused and leave the mapping
  (`rw-s`). `20261107-195901-system`: 13 checks, 0 bad, the control refused.
- **Sources**: AnyPS5 `Export.cpp:377`, test `core/libs/tests/GuestMemory.cpp:404`.

### sceKernelSetVirtualRangeName

- **Signature**: `int sceKernelSetVirtualRangeName(const void *addr, uint64_t len, const char *name)` (AnyPS5 `Api.hpp:238`).
- **PS5**: names the range (replacing older names inside it); names keep at most 31 characters
  (AnyPS5 `Export.cpp:544-552`); VirtualQuery reports it (`:92-106`). Not in Kyty.
- **Errors**: EFAULT for a null name (`:546`, test `GuestMemory.cpp:207`, 0x8002000E); EINVAL for
  a null address, len 0 or overflow (`:547`).
- **Ariel**: Ariel's range-name table; optionally also `prctl(PR_SET_VMA, PR_SET_VMA_ANON_NAME)`
  for debugging where the board kernel supports it.

### sceKernelVirtualQuery

- **Signature**: `int sceKernelVirtualQuery(const void *addr, int flags, VirtualQueryInfo *info, uint64_t info_size)` (AnyPS5 `Api.hpp:230`).
- **Layout** (AnyPS5 `SceTypes.hpp:157-179`, 72 bytes, align 8): `start` u64, `end` u64, `offset`
  u64, `protection` i32, `memory_type` i32, one byte of bits (`is_flexible`, `is_direct`,
  `is_stack`, `is_pooled`, `is_committed`, `is_gpu_prt`, `amm_usage`, `reserved`), `name[32]` at
  33, `gpu_mask_id` at 65, `reserved2` at 66.
- **PS5** (AnyPS5 `Export.cpp:383-476`): zeroes the info, then: a reservation reports only start /
  end; a known mapping reports its extent, protection, direct or flexible, memory type, offset into
  direct memory, committed, name; with flag 1 (find next) the next mapping above is used. Memory
  unknown to the tables (stacks, the host's own) reports the host region, flexible, committed.
  Not in Kyty.
- **Errors**: EINVAL for null info or info_size < 72; EACCES for unmapped or unreadable memory
  (`:384`, `:461`, `:469`).
- **Ariel**: the same order over Ariel's tables (reservations, mappings, names), then
  `/proc/self/maps` for the rest; `is_stack` from the thread table. **Since the clean-room
  rewrite of 2026-12-20** (`research/clean-room/kernel_direct.md` is the behaviour of record):
  mappings are looked up before reservations, and a loaded module's image (the records
  `ariel_gpu_image` makes) answers as host memory with the segment's own protection (before: as
  direct memory, with the buffer offset given as a direct-memory offset, which was wrong). No
  title log queries an image address.
- **Open**: `is_gpu_prt`, `amm_usage`, `gpu_mask_id` are left 0 (no source sets them).
