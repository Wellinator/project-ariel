# kernel_direct.c (libkernel memory): clean-room specification

Status: written 2026-12-20, step 1 of the clean-room rewrite (`research/clean-room/README.md`).
Scope: eight top-level definitions of `system/libs/kernel_direct.c` that the audit of 2026-12-08
found copied or closely paraphrased from AnyPS5 (`mmap`, `munmap`, `mprotect`,
`sceKernelVirtualQuery`, `sceKernelBatchMap2`, `sceKernelGetPageTableStats` and two helpers used
only by them). The rest of the 3,196-line file stays as it is and is Ariel's own. This file is the
whole input of the implementer of step 2 for these functions.

## 0. Rules for the implementer

- Read this file, the rest of `system/libs/kernel_direct.c` (everything the cut leaves),
  `system/libs/kd_maps.h`, `system/libs/process.h`, `system/test_kmem.c`, `system/test_direct.c`,
  `system/Makefile`, `system/libs/nid_table.c`, `research/libkernel-spec/memory-model.md`,
  `memory-map.md`, `memory-ranges.md` (the sections named below only), FreeBSD 11's
  `sys/vm/vm_mmap.c`, `sys/sys/mman.h`, the FreeBSD `mmap(2)`, `munmap(2)`, `mprotect(2)` manual
  pages, and Linux's `mprotect(2)`, `mmap(2)` and `proc(5)` manual pages.
- Do **not** read `private/references/` (AnyPS5, Kyty, shadPS4, prosper: GPL or no licence), the
  removed definitions, or their git history (`git log -p`, `git show`, `git blame` of those lines),
  nor `private/license-audit-20261208/`. Do not read `research/libkernel-spec/batch2.md` rows
  for `GetPageTableStats` and `BatchMap2`, or `batch3.md` "Memory": they restate the old code.
- First run the cut (section 1) without opening the old bodies, then write the functions from
  this file. Where a fact below is cited to AnyPS5 it is restated as a fact about the console's
  interface (evidence rank 6, `docs/PS5-ALIGNMENT.md` "When the sources disagree"); you do not need
  the source and must not look for it. Where this file says **implementer's choice**, nothing but
  an implementation says how: choose your own way.
- **No hand deletion.** The command below is the whole cut; do not delete or open anything else
  of the old code by hand. Lines it leaves are kept on purpose (listed below).

## 1. The cut list

```
python -I tools/clean_room_cut.py system/libs/kernel_direct.c ariel_mmap mmap_fail ariel_munmap ariel_mprotect sceKernelVirtualQuery vq_name sceKernelBatchMap2 sceKernelGetPageTableStats define:P_EACCES lines:2369-2377 --spec research/clean-room/kernel_direct.md
```

Run on a copy of `main` at the 2026-12-20 commit: exit 0, 10 cuts, 201 lines. `lines:2369-2377` is the comment
block above `struct virtual_query_info` that describes the old query (the struct itself is kept);
the line numbers are those of the 2026-12-20 commit: if `kernel_direct.c` has changed since, the main session
re-derives them before handing the file over. `define:P_EACCES` takes the define with the comment
above it that restates the old `mprotect`; define FreeBSD's EACCES (13) yourself.
`mmap_fail` is used only by `ariel_mmap`; `vq_name` only by `sceKernelVirtualQuery`. Kept on
purpose (ABI layouts or FreeBSD values, not AnyPS5's code): `struct virtual_query_info` and its
asserts, `VQ_FLEXIBLE` / `VQ_DIRECT` / `VQ_COMMITTED`, `SCE_EACCES`, `struct batch_map_entry` and
its assert, the `P_*` defines (FreeBSD's numbers), `do_mprotect`, `inside_maps`,
`sceKernelMprotect`, `sceKernelMtypeprotect`.

Looked at around each cut (on the copy): what remains next to them is the kept ABI structs, the
`VQ_*` and `P_*` defines, `inside_maps` / `do_mprotect` with their own comment (the kept
`sceKernelMprotect`), and the comment of `struct batch_map_entry` (the entry's layout only).

## 2. The functions

Codes: the `sce*` calls answer `0x80020000 | FreeBSD errno` (EINVAL 0x80020016, ENOMEM
0x8002000C, EACCES 0x8002000D, EFAULT 0x8002000E). The POSIX names (`mmap`, `munmap`,
`mprotect`) answer -1 (`MAP_FAILED` for `mmap`) and set the calling thread's errno in FreeBSD
numbering (`ariel_thread()->errno_bsd`; EINVAL 22, ENOMEM 12, EACCES 13). The PS5 page is
16 KiB (`PS5_PAGE`; `research/libkernel-spec/memory-model.md`). Protection bits: 1 CPU read,
2 CPU write, 4 CPU execute, 0x10 GPU read, 0x20 GPU write; the defined mask is 0x3F7
(`memory-model.md`, "Protection bits": AnyPS5 and Kyty, rank 5 for 1/2/4/0x10/0x20, rank 6 for
0x100/0x200 and the mask).

### 2.1 `mmap` (`ariel_mmap`)

- **Role.** libkernel `mmap`, NID `BPE9s9vQQXo` (`nid_table.c`). Called by the titles' own code
  and `libc.prx` (import coverage, batch 3).
- **Signature.** `void *ariel_mmap(void *addr, size_t len, int prot, int flags, int fd, int64_t off)`.
- **Flag values** (FreeBSD `sys/sys/mman.h`, rank 3): `MAP_SHARED` 0x1, `MAP_PRIVATE` 0x2,
  `MAP_FIXED` 0x10, `MAP_ANON` 0x1000, `MAP_EXCL` 0x4000, `MAP_ALIGNED_SUPER` 0x1000000
  (`MAP_ALIGNED(1)`).
- **What the title observes.** These answers, each EINVAL unless named otherwise; where two
  apply, the earlier in this list is the one returned (the order is observable only between an
  error and the stop of the fourth rule):
  1. `len` 0, `len` that overflows when rounded up to 16 KiB, or a `prot` bit outside 0x7
     (FreeBSD `kern_mmap`: size 0, prot outside `PROT_READ|PROT_WRITE|PROT_EXEC`, rank 3).
  2. `MAP_EXCL` without `MAP_FIXED`; `MAP_SHARED` together with `MAP_PRIVATE` (FreeBSD
     `kern_mmap`, rank 3).
  3. `MAP_ANON` without `MAP_SHARED` or `MAP_PRIVATE` means private anonymous memory (FreeBSD
     `mmap(2)`: anonymous mappings are private unless shared is asked). `MAP_ALIGNED_SUPER` is not
     part of the kind of mapping.
  4. Supported kinds: private anonymous, private anonymous fixed, private anonymous fixed with
     `MAP_EXCL`. Any other set of flags (a file mapping, shared anonymous memory, or any further
     flag bit) **stops the run by name** (`ariel_stop`), giving the flags and the descriptor: not
     modelled (Ariel's rule against invented answers; `research/libkernel-spec/batch3.md` lists it
     as "not yet").
  5. `fd` other than -1, or `off` other than 0 (FreeBSD `kern_mmap`: `MAP_ANON` with `fd != -1`
     or `pos != 0`, rank 3).
  6. Fixed: an address not on the 16 KiB grid, or an end that overflows (FreeBSD `kern_mmap`:
     the fixed address's alignment and wrap checks, with the PS5's page, rank 3).
  7. Fixed with `MAP_EXCL` over a range that holds a mapping (a range only reserved is not a
     conflict): EINVAL (FreeBSD `mmap(2)` ERRORS: "Both MAP_FIXED and MAP_EXCL were specified,
     but the requested region is already used by a mapping"). Tested in `test_kmem` 15x.
  8. Otherwise the memory is made as flexible memory, the same map `sceKernelMapFlexibleMemory`
     makes (charged to the flexible budget, reported by `sceKernelVirtualQuery` as flexible and
     committed, with `prot` as the PS5 protection): `len` rounded up to 16 KiB; a fixed map passes
     the fixed flag 0x10, and with `MAP_EXCL` also the no-overwrite flag 0x80; a non-fixed map
     treats `addr` as the placement hint the flexible map takes, and with `MAP_ALIGNED_SUPER` is
     placed on a 2 MiB boundary (FreeBSD: `MAP_ALIGNED_SUPER` chooses superpage-aligned space for
     a non-fixed map and has no effect on a fixed one; the amd64 superpage is 2 MiB; rank 3).
     A fixed map without `MAP_EXCL` inside a reservation replaces what it covers, as the flexible
     map does (`test_kmem` 15x, last control).
  9. A refusal by the flexible map: EINVAL when it answered EINVAL, else ENOMEM (FreeBSD
     `vm_mmap_to_errno`: no space or an unavailable address is ENOMEM, other failures EINVAL;
     `mmap(2)`: "MAP_FIXED was specified and the addr argument was not available", "MAP_ANON was
     specified and insufficient memory was available"; rank 3).
  10. Success returns the mapped address; errno is not touched.
- **Known difference, kept.** FreeBSD also refuses a fixed range below or above the map's bounds
  with EINVAL; Ariel answers what the flexible map answers there (ENOMEM). Not changed: no title
  has shown either; listed in section 4.
- **Test control to keep.** Under `-DKMEM_EXCL_MUTATION=1` (`system/Makefile`, `test_kmem_m22`)
  `MAP_EXCL` must be dropped (the map behaves as fixed without it), so that 15x fails as its
  control requires.

### 2.2 `munmap` (`ariel_munmap`)

- **Role.** libkernel and libScePosix `munmap`, NID `UqDGjXA5yUM` (two rows in `nid_table.c`).
- **Signature.** `int ariel_munmap(void *addr, size_t len)`.
- **What the title observes.** The range is widened to the 16 KiB grid: the start rounded down,
  the end (`addr + len`) rounded up (FreeBSD `kern_munmap`: the address rounded down, the size
  grown by the offset and rounded up, rank 3). EINVAL (-1, errno 22) for: `len` 0 (FreeBSD:
  size 0 is EINVAL); a widened start of 0 (FreeBSD: below the map's minimum is EINVAL; the PS5's
  user range starts above 0); a widened range that overflows (FreeBSD: wrap is EINVAL); and any
  refusal of `sceKernelMunmap` for the widened range. Else 0, with the range unmapped exactly as
  `sceKernelMunmap` does it (a range outside the title's arena stops the run there, by name:
  `sceKernelMunmap`'s own rule, unchanged).

### 2.3 `mprotect` (`ariel_mprotect`)

- **Role.** libkernel and libScePosix `mprotect`, NID `YQOfxL4QfeU` (two rows). Title E's UI
  middleware calls it (`research/libkernel-spec/posix-title-e.md`, `title-e-lot2.md` "mprotect").
- **Signature.** `int ariel_mprotect(void *addr, size_t len, int prot)`.
- **What the title observes.**
  - `len` 0: 0, nothing changed.
  - A null `addr`, or `addr + len` overflowing: -1, EINVAL (the overflow: FreeBSD
    `kern_mprotect`, rank 3; the null address: rank 6, and unobservable apart from that check,
    since the host refuses page 0 with EINVAL's path anyway).
  - `prot` bits outside 0x3F7 are dropped, not refused (FreeBSD `kern_mprotect` masks `prot` with
    `VM_PROT_ALL`, rank 3; the PS5 mask, section 2).
  - The change itself is `sceKernelMprotect`'s (the kept `do_mprotect`: the same rounding, host
    translation and record update). When the host refuses: errno **EACCES 13** if the host's
    error was EACCES or EPERM, else **EINVAL 22**. Source: FreeBSD `kern_mprotect` returns EACCES
    for `KERN_PROTECTION_FAILURE` ("the calling process was not allowed to change the protection
    to the value specified", `mprotect(2)`), ENOMEM for a resource shortage and EINVAL otherwise
    (rank 3); Linux's EACCES ("the memory cannot be given the specified access", e.g. a shared
    file mapping opened read only, asked to write) and EPERM (the kernel refusing the change by
    policy) are both the FreeBSD "not allowed" case. Tested in `test_kmem` 9.
  - Success: 0.

### 2.4 `sceKernelVirtualQuery`

- **Role.** libkernel, NID `rVjRvHJ0X6c`. Title E's track claimed and supplied it (`private/coverage/claims.tsv`);
  `research/libkernel-spec/memory-ranges.md` "sceKernelVirtualQuery" holds the PS5 facts.
- **Signature.** `int sceKernelVirtualQuery(const void *addr, int flags, struct virtual_query_info *info, uint64_t info_size)`.
- **The info** (72 bytes, kept in the file; `memory-ranges.md` "Layout", rank 6 for the
  layout, shadPS4 agrees on the size and the first fields: rank 5 there): `start` u64 @0, `end`
  u64 @8, `offset` u64 @16, `protection` i32 @24, `memory_type` i32 @28, one byte of bits @32
  (bit 0 `is_flexible`, 1 `is_direct`, 2 `is_stack`, 3 `is_pooled`, 4 `is_committed`, then
  `is_gpu_prt`, `amm_usage`, reserved), `name[32]` @33, `gpu_mask_id` @65, `reserved2` @66.
- **What the title observes.**
  - A null `info`, or `info_size` below 72: EINVAL, `info` untouched.
  - Otherwise `info` is first zeroed (all 72 bytes), then filled from the first of these that
    holds:
    1. **A mapping Ariel made** (direct or flexible) holds `addr`; or, with flag bit 0 (find
       next), none holds it and a mapping lies above it: the lowest such mapping. `start` / `end`:
       the extent of the whole map call that made it (Ariel's model: one call may be several
       records, `memory-map.md`; `kd_maps.h` `kmr_extent`), `protection` its PS5 protection,
       `is_committed` 1, and `is_direct` or `is_flexible`; for direct memory `memory_type` its type
       and `offset` the direct-memory offset that corresponds to `start`. `name`: the name given
       with `sceKernelSetVirtualRangeName` to the range at `addr` (or at `start` when `addr` lies
       below it), the newest name where several cover it (the name table keeps the newer entry
       later; `name_drop`'s comment), or empty. Answer 0.
    2. **A reservation** holds `addr` (`sceKernelReserveVirtualRange`): `start` and `end` of the
       reservation, every other field 0. Answer 0. Ariel checks mappings before reservations
       because its maps inside a reservation replace the reservation's pages (Ariel's own order,
       recorded in `memory-ranges.md`). Flag bit 0 does not search above for reservations.
    3. **Memory neither knows** (a thread stack, a loaded module's image, the host's own memory):
       the host's region that holds `addr`, read from the process's memory map (Linux `proc(5)`,
       `/proc/self/maps`): `start` / `end` that region's bounds, `protection` 1 plus 2 when
       writable plus 4 when executable, `is_flexible` and `is_committed` 1, `name` as in 1 (the
       name at `addr`). A region that is not readable, an address in no region, or a map that
       cannot be read: **EACCES**. Flag bit 0 does not search above here either.
  - Errors: EINVAL, EACCES as above (`memory-ranges.md` "Errors": EINVAL for a null info or a
    size below 72; EACCES for unmapped or unreadable memory, rank 6; shadPS4 also answers EACCES
    for an address it does not know: rank 5 for that).
  - `is_stack`, `is_pooled`, `is_gpu_prt`, `amm_usage`, `gpu_mask_id` stay 0 (no source sets them;
    `memory-ranges.md` "Open").
- **Locking.** Holds the memory lock (`MEM_LOCK`) for the whole call, as every query here.
- **How** the host region is found is the **implementer's choice** (any reading of the process's
  memory map that gives the same bounds and permissions).

### 2.5 `sceKernelBatchMap2`

- **Role.** libkernel, NID `kBJzF8x4SyE`. Title D calls it (its first run on the image stopped
  there, `private/progress/import-progress.md` 2026-11-22; `test_kmem` reproduces title D's
  batches).
- **Signature.** `int sceKernelBatchMap2(struct batch_map_entry *e, int n, int *n_out, int flags)`.
- **The entry** (0x20 bytes, kept in the file; AnyPS5 and shadPS4 agree, rank 5): `start` (in /
  out) @0, `offset` u64 @8, `length` u64 @0x10, `prot` u8 @0x18, `type` u8 @0x19, reserved i16
  @0x1A, `op` i32 @0x1C. Operations (both agree, rank 5): 0 map direct memory, 1 unmap, 2 protect,
  3 map flexible memory, 4 change type and protection.
- **What the title observes.**
  - A null `e` or a negative `n`: EINVAL at once, `*n_out` not written (rank 6; shadPS4 differs:
    it answers 0 for `n` <= 0 and refuses a null `e` only when there is an entry, writing
    `*n_out`. Kept as now; section 4).
  - The entries run in order. An entry with `length` 0 or `op` outside 0..4 is EINVAL (both
    sources, rank 5). Each operation answers what the single call answers: op 0 as
    `sceKernelMapDirectMemory(&start, length, prot, flags, offset, 0)` with the batch's `flags`;
    op 1 as `sceKernelMunmap(start, length)`; op 2 as `sceKernelMprotect(start, length, prot)`;
    op 3 as the flexible map (`map_flexible(&start, length, prot, flags, NULL)`) with the batch's
    `flags` unchanged (unlike `sceKernelMapFlexibleMemory`, flag 0x8000 is not dropped here, so it
    is refused with the other unknown flags: today's answer, kept);
    op 4 as `sceKernelMtypeprotect(start, length, type, prot)`. A map writes the chosen address
    back into the entry's `start`.
  - The first entry that fails ends the batch: its code is the answer; entries before it stay
    done (nothing is undone). `*n_out`, when `n_out` is not null, receives the number of entries
    done before the failure (all `n` on success, 0 when the first fails) (both sources, rank 5).
  - Success: 0.
- **Locking.** The whole batch runs under one hold of the memory lock (no other thread's memory
  call interleaves; the lock is recursive, so the single calls take it again), and there is no
  wait for the GPU before it (`sdk/PROPOSAL-vm-unmap-sync/` Amendment 1, A1). Op 1 is the unmap
  without "replace" (`munmap_locked(start, length, <a name for the log>, false)`), so the log names
  the batch.

### 2.6 `sceKernelGetPageTableStats`

- **Role.** libkernel, NID `tZ2yplY8MBY`. Imported by the titles' `libc.prx` (`research/libkernel-spec/batch2.md`
  scope note); title D's own code calls it on the board (2026-12-28).
- **Signature.** `int sceKernelGetPageTableStats(int *cpu_total, int *cpu_avail, int *gpu_total, int *gpu_avail)`.
- **What the title observes.** Any null pointer: EFAULT, nothing written (rank 6). Otherwise 0 and
  four counts: the CPU's and the GPU's page-table pool size and how much of it is free. The
  console's values have no source; Ariel answers its own decided model (section 4, decision 1):
  totals 8192, available 8192 less the 2 MiB blocks any title mapping touches, each counted once,
  floored at 0; Ariel's maps are CPU and GPU at once, so the two pairs are equal.
- **Locking.** Under the memory lock.

## 3. Internal contract

- Exported symbols and their callers: `ariel_mmap`, `ariel_munmap`, `ariel_mprotect` (NID table;
  `test_kmem.c` declares `ariel_mmap` and `ariel_mprotect`), `sceKernelVirtualQuery` (NID table,
  `test_direct.c`, `test_kmem.c` with their own copies of the 72-byte layout),
  `sceKernelBatchMap2` (NID table, `test_kmem.c` with its own 0x20-byte entry),
  `sceKernelGetPageTableStats` (NID table). Signatures as above.
- What the new code uses from the kept file: `MEM_LOCK()` (recursive, released at scope exit),
  `ARIEL_CALL` / `ARIEL_CALL_HOT` (the call trace line, first statement of every export as in the
  rest of the file), `map_at`, `kmr_above`, `kmr_extent`, `kmr_first` / `kmr_next` (`kd_maps.h`),
  `resv_holding`, `maps_overlap`, `map_flexible_aligned(addr, len, prot, flags, name, align)`,
  `map_direct(addr, len, prot, flags, off, alignment, name)`, `map_flexible`, `munmap_locked`,
  `sceKernelMunmap`, `sceKernelMprotect`, `sceKernelMtypeprotect`,
  `do_mprotect(addr, len, prot, &host_errno)` (answers EINVAL and gives the host's errno when the
  host refused), `g_names` / `g_nnames` (the range-name table: `va`, `len`, `name[32]`),
  `g_maps`, `ariel_thread()->errno_bsd`, `ariel_stop`.
- The name lookup must keep `name_drop`'s assumption: where entries overlap, the later entry in
  `g_names` is the newer name and wins.

## 4. Constants and choices

| Constant | Source |
|---|---|
| 16 KiB page; prot bits 1/2/4/0x10/0x20 | `memory-model.md` (rank 5) |
| 0x3F7 defined protection mask | rank 6 (AnyPS5); used by kept code too |
| `MAP_*` values, mmap / munmap / mprotect error rules | FreeBSD 11 `mman.h`, `vm_mmap.c` (rank 3) |
| 2 MiB placement for `MAP_ALIGNED_SUPER` | FreeBSD superpage on amd64 (rank 3) |
| 72-byte info, 0x20-byte batch entry, ops 0..4 | section 2 (rank 5 / 6, layouts) |

**Decided by the main session, 2026-12-20** (from the recommendations of this spec's first
version; record each in `docs/DECISIONS.md` with the step's commit):

1. **Page-table pools: 8192 entries each, counted in 2 MiB blocks.** 8192 is the console's
   published 16 GB of memory in 2 MiB blocks (16 GiB / 2 MiB; derived 2026-12-22, not a measured console
   value); the counting is Ariel's own choice. Each 2 MiB block that
   any title mapping touches counts **once**
   (one x86-64 page-directory entry covers 2 MiB, so mappings sharing a block share its page
   table); available = 8192 less that count, floored at 0; the CPU and GPU pairs equal. A
   deliberate difference from the old per-record count, listed in the commit;
   `system/test_kd_maps.c` (`t_pt_used`) and `system/libs/kd_maps_linear.h` (`kml_pt_used`)
   change with it. The settling source stays the title's `libc.prx` (rank 2).
2. **Host protection from PS5 bits (any of 0x113 read, any of 0x222 read and write, 4 read and
   execute): Ariel's own choice**, in kept code (`map_direct`, `map_flexible_aligned`,
   `do_mprotect`, the view remap near line 2784), not in this cut. Write and execute implying read
   is forced by the host (x86-64 writable or executable pages are readable without protection
   keys); the GPU bits granting CPU access and 0x100 / 0x200 have no source.
3. **mprotect's EACCES for a host EACCES or EPERM: per FreeBSD** (`kern_mprotect`, rank 3),
   section 2.3.
4. **`sceKernelBatchMap2` with a null `e` or `n` < 0: the current answer kept** (EINVAL, `*n_out`
   not written; rank 6, shadPS4 differs).

Still open (not decided): **`mmap` fixed beyond the user range** answers ENOMEM, FreeBSD EINVAL;
kept for this step.

## 5. Tests

- **Requirements (stand):** `test_kmem` 15x (FIXED | EXCL over a direct view EINVAL, over a range
  only reserved mapped, FIXED without EXCL replaces; control `test_kmem_m22`); `test_kmem` 9
  (mprotect: host EACCES gives 13, an unmapped range 22, null EINVAL, length 0 is 0, read only
  accepted; its controls), now backed by FreeBSD; every VirtualQuery check in `test_kmem`
  (10a, 10f, 15*, the batch-map cases) and `test_direct` (a query of a mapping, "VirtualQuery finds
  nothing there" after the unmap); the batch-map cases of `test_kmem` (title D's sequences, the
  unmap's GPU-wait stop).
- **Pinning AnyPS5-only behaviour (rewrite from this spec):** none of the above pins the
  page-table constants. `system/test_kd_maps.c` `t_pt_used` and `kd_maps_linear.h` `kml_pt_used`
  re-implement today's per-record granule count for the differential test (`test_kd_maps.c`
  line 874): both change with decision 4.1 (each block counted once). `test_kmem` 10g pins AnyPS5's
  zero-on-reuse policy (`pool_zero_reused`, not in this cut; the audit rates it low).
- **New checks the implementer adds** (each with a control that fails): `mmap` EINVAL for each of
  rules 1, 2, 5 and 6; `MAP_ALIGNED_SUPER` placing a non-fixed map on 2 MiB; a fixed map with it
  unchanged; `munmap` with an unaligned address widening both ends; `sceKernelBatchMap2` stopping
  at a length-0 entry with `*n_out` the count before it; `sceKernelGetPageTableStats` EFAULT for a
  null output and its counts after one mapping; `sceKernelVirtualQuery` of a thread stack
  (flexible, committed, read and write) and of an unreadable host page (EACCES).

**Confirmed 2026-12-20 (main session):** the points above as written, including the named stops for `RTLD_TRACE` and `RTLD_NOLOAD` (no source for their answer here) where they apply.
