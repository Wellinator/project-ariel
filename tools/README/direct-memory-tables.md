# The direct-memory tables: the ordered tree, its users and their tests

Part of [the command line and the LAN test bench](../README.md).

## The ordered tree for the direct-memory tables (`system/libs/kd_rbtree.h`)

A header-only, intrusive red-black tree for `kernel_direct.c`'s tables (step S2 of the
direct-memory churn work, `sdk/PROPOSAL-direct-memory-pool.md`, note of 2026-12-02; since S3 the
allocations of `kernel_direct.c` are on it, below). The shape is FreeBSD's `vm_map` (entries ordered by address, each with
the free gap before it and `max_free` over its subtree), balanced red-black instead of splayed.

- The node (`struct kd_rb_node`: parent, left, right, colour) is embedded in the caller's entry
  (`kd_rb_entry`); the tree never allocates and never compares. Insert: the caller descends with
  its own comparisons to `(parent, link)`, then `kd_rb_insert(root, node, parent, link, aug)`.
  `kd_rb_erase(root, node, aug)`; `kd_rb_first / last / next / prev`; `kd_rb_lower_bound` and
  `kd_rb_floor` with a comparison callback; `kd_rb_aug_path(node, aug)`.
- The augmentation contract (in the header): `aug(n)` recomputes n's fields from its own and its
  children's; the tree re-runs it after the link, from the lowest changed node up to the root on
  insert and erase (erase's two-child case starts at the successor's old parent), and on both
  nodes of every rotation. A field that depends on a neighbour (the gap to the predecessor) is the
  caller's: it sets the successor's gap after an insert or erase and calls `kd_rb_aug_path`.
- `system/test_rbtree` (make check): 10^6 random operations (xorshift64*, fixed seed; the live
  count swept to 20,000) against a sorted array: first-fit inserts, inserts at a random free
  place, erases, a floor and a lower bound on every operation; every 1,000 operations (every one
  for the first 2,000) the order both ways, the red-black invariants (root black, no red-red,
  equal black height, parent pointers) and every gap, `max_free`, `max_end` and `cnt` (the
  subtree's entry count: a sum, so a node augmented in the wrong order shows, where a max hides
  it) recomputed from scratch. On those operations `max_end` and `cnt` are also checked right
  after `kd_rb_insert` / `kd_rb_erase` returns, before the caller's own walk from the successor
  (that walk would repair a path the tree missed). The first fit (alignment by division, any
  multiple of 16 KiB, `alloc_direct`'s candidate rule) descends left first, pruning on
  `max_free` and `max_end`, and must agree with the linear loop on every query; at 16 KiB each
  query must stay within 12 log2(n + 1) + 12 visits. Cost in node visits (the tree's walks, aug
  calls, the caller's descent), not time: at n = 1,000 and 16,000 under churn, the worst insert,
  erase and first fit (16 to 64 KiB alignments) must stay within 12 log2 n and grow less than 2
  times from 1k to 16k. 12 log2 n is an empirical bound (random trees stay near height
  1.2 log2 n); the proven worst case is about 12 log2(n + 1) + 12 (an erase is at most six walks
  no longer than the height, which is at most 2 log2(n + 1), plus three rotations). The ratio
  check catches O(n) (16 times) but not O(log^2 n) (1.96 from 1k to 16k).
- Measured (the seed above): worst visits insert 48 / 60, erase 48 / 61, first fit 29 / 38 (mean
  12.2 / 16.9) at n = 1,000 / 16,000; ratios 1.25, 1.27, 1.31; height up to 19 at 20,009 live.
  The random run's first fits (live up to 20,000), mean / max visits: 16 KiB 14.1 / 37 (each
  query within its bound), 32-256 KiB power of two 55.7 / 2,957, 48-240 KiB not a power of two
  60.0 / 2,881, 2 MiB 497.7 / 8,255.
- Coarse alignment: every alignment above 16 KiB is affected, not only 2 MiB. A gap can be long
  enough (`max_free`) and still hold no aligned start, so the search enters subtrees that give
  nothing; the cost is not bounded by log n. Each node is visited at most once, so the worst is
  about n + h visits, never worse than the linear loop (which the review measured at a mean index
  of 3,857-5,283 entries for the 2 MiB queries, against the tree's mean of 498 visits). FreeBSD's
  answer is to over-search for `max_free >= len + a - 16 KiB`, which always fits but can skip an
  earlier aligned fit: it changes which address is returned, so it is an option to decide in S3,
  not adopted.
- Controls (`KD_RB_MUTATION`): 1 no augment after a rotation, 2 erase's successor case
  re-augmented from the successor instead of its old parent, 5 no augment walk when the
  successor is the erased node's right child, 6 a rotation augmenting the upper node before the
  lower: each gives `[bad] aug`; 3 the uncle's recolour skipped in insert gives `[bad] rb`; 4 the
  first fit as a full in-order walk and 7 insert augmenting the whole tree give the same answers
  and `[bad] cost` only (both run with 10^5 random and 2 x 10^4 cost operations: O(n) each).

### The allocations on the tree (`system/libs/kd_blocks.h`, S3)

`kernel_direct.c`'s table of direct-memory allocations: blocks keyed by offset, augmented with the
gap to the predecessor, `max_free` and `max_end`, nodes from a fixed pool of 65,536 (a free list;
the full table's ENOMEM unchanged). `kdb_fit` (the exact first fit, alignment by division, the
overflow guard: len above the limit and a wrapping alignment answer no fit), `kdb_insert`,
`kdb_erase`, `kdb_holding`, `kdb_query` (FIND_NEXT), `kdb_covered`, `kdb_cuts`, `kdb_cut`,
`kdb_remove`, `kdb_overlaps`, `kdb_available`. Titles D and E both run it
(`sdk/PROPOSAL-direct-memory-pool.md`, note of 2026-12-03).

- `system/test_kd_blocks` (make check): the old sorted array kept verbatim as a test-only reference
  (`system/libs/kd_linear.h`, never in ariel-run); 10^6 seeded random operations (allocate with
  random starts, ends and alignments including 48 KiB and up to 1 GiB; release whole, partial,
  across blocks, checked or not; DirectMemoryQuery with flags 0-3; AvailableDirectMemorySize; the
  lookups map_direct and the overlay loop use) through both sides with kernel_direct.c's argument
  checks: every result and error identical; every 1,000 operations the in-order dumps, the
  red-black invariants and every augment recomputed; a table of 64 for the full table's ENOMEM and
  the release's stop; the cost in visits at 1k / 16k live (allocate within 2 x 12 log2 n, release
  4 x, query 1 x; each worst grows less than 2 times); the overflow cases. About 15 s.
- Controls (`KDB_MUTATION`, run with 10^5 operations): 1 the search ignores start and 2 alignment
  by mask give `[bad] diff`; 3 the successor's gap left on remove gives `[bad] aug`; 4 the first
  fit as an in-order walk gives `[bad] cost` only; 5 the overflow guard removed gives
  `[bad] overflow`. `test_kmem_m17` (the guard removed in kernel_direct.c) fails `test_kmem` 14o.

### The mapping records on trees (`system/libs/kd_maps.h`, S4)

`kernel_direct.c`'s mapping records (the array `g_maps` and its qsorted index `g_by_va` before):
one fixed pool of 65,536 records (a free list; the table-full errors unchanged), each in the VA
tree (keyed by address, augmented with the subtree's largest end: an interval tree), in the
direct-view tree when direct (keyed by direct offset, augmented with the largest direct end: views
may alias), and in its map call's serial ring. `kmr_holding` (map_at, ariel_gpu_range,
VirtualQuery), `kmr_above` (FIND_NEXT), `kmr_meet_first` / `kmr_meet_next` (maps_overlap,
arena_free, mprotect, Mtypeprotect, the removals), `kmr_dv_first` / `kmr_dv_next` (release_direct
and the display move), `kmr_extent` (VirtualQuery's extent), `kmr_cut` (the ring split with the
new serial), `kmr_sort_birth` (a collected set in the array's old order, the order the removals
ran in). Since S5 the VA tree also keeps a gap augment (the subtree's first start and its longest
gap between records), and `kmr_choose_va` is choose_va's first fit: a descent finds the lowest
candidate free of records, the few other ranges (reservations, the low 64 KiB, the hole) sorted
and merged beside it move the search past one in the way; the same address as the old busy list
(inputs whose sums could wrap past 2^64 take an exact emulation of `va_first_fit`). Every walk
O(log n + k), GetPageTableStats O(1) (a running count), but choose_va at alignments above 16 KiB (gaps long
enough but without an aligned start may be entered: never more than the old list's walk). Titles D
and E (direct maps) and title F (flexible maps) run it (`sdk/PROPOSAL-direct-memory-pool.md`, note
of 2026-12-03, S4).

- `system/test_kd_maps` (make check): the old array and index kept verbatim as a test-only
  reference (`system/libs/kd_maps_linear.h`, never in ariel-run); 10^6 seeded random operations
  through both sides with kernel_direct.c's sequences around them: map calls (1-4 direct pieces,
  aliasing views, flexible GPU or CPU-only, a refused piece undone, a fixed map over records),
  unmaps (whole, a middle hole, only the low or the high end cut, runs, any range), releases of
  direct offsets, the display move, mprotect / Mtypeprotect, and on every operation the lookups
  (holder, the old index every 256th, meets, views of an offset range, VirtualQuery with its
  extent, inside_maps, the page-table count). Every result identical, and every removal's records
  in the old order. Every 1,000 operations: the address, view and array-order dumps, the serials
  as a partition, one ring per serial, both trees' red-black invariants and augments recomputed.
  A table of 64 for the full table's refusals and stops; the cost in visits at 1k / 16k live
  (lookup, meets, view query within 12 log2 n, a cut within 6 x; each worst grows less than 2
  times). About 10 s.
- Controls (`KMR_MUTATION`, run with 10^5 operations): 1 the VA tree not re-augmented at a cut
  gives `[bad] aug`; 2 the view tree not given a cut's upper part `[bad] view`; 3 the serial ring
  not split at a cut `[bad] serial`; 4 the lookup without its end check `[bad] diff`; 5 the lookup
  as an in-order walk `[bad] cost` only; 9 and 10 the running block count wrong at a link and at a removal `[bad] diff`. In `test_kmem`, case 11 fails with 4 (`test_kmem_m1`)
  and 5 (`test_kmem_m2`), which replace the deleted index's two controls.
- `system/test_kd_choose_va` (make check, S5): the old choose_va search (every record into a list
  with the low 64 KiB, the hole and the reservations, sorted, merged, `va_first_fit` from the hint
  then from the arena) kept verbatim as a test-only reference (`system/libs/kd_choose_va_linear.h`);
  10^6 seeded random operations (maps placed by the search or fixed, unmaps with cuts,
  reservations added and removed, overlapping records), each with one search through both sides:
  hints none, in the records' region (aligned or any byte), below the arena, at the hole, at the
  arena's end, at a record's or reservation's edge, anywhere; alignments 16 KiB to 2^63 (powers of
  two and other multiples of 16 KiB, rarely 4-12 KiB); lengths a page to any 64-bit value. Every
  address or error identical; every 1,000 operations the VA tree's red-black invariants and its
  augment recomputed from an in-order walk. The cost in visits at 1k / 16k live records with 16
  reservations: the worst search at 16 KiB within 4 x 12 log2 n and growing less than 2 times
  (2 MiB said, not judged). About 50 s (the reference sorts every record on each call).
- Controls (`KMR_MUTATION`, run with 10^5 operations): 6 the gap fields not updated at a cut gives
  `[bad] aug`; 7 a collision with the other ranges ignored `[bad] diff`; 8 the search as an
  in-order walk `[bad] cost` only.
