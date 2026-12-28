# Proposal: the title's direct memory as one cached pool (2026-11-24)

Status: **approved 2026-11-24** (the author: "Prossiga", which approves the recommended options:
1 2A, 2 3A, 3 4A, 4 the order S1 to S4 with S1 now). **S1-S4 done 2026-11-25** (T1-T6 passed; section "S4: T5 and T6"). The told size rounded down to 512 MiB on 2026-12-05 (title F; `docs/DECISIONS.md`). S1 done (review PASS), S2 done. **The told size, 2026-11-24** (the author: "Prossiga com a opção A, mais alinhada ao PS5"): option A, the console's 13,824 MiB when the board can back it, T6 as the proof (section "S4: the told size"). The author, 2026-11-24, to the plan that
put the pool's form "not now": "esqueça atalhos e 'agora não', estamos de frente a um problema
real e que precisa ser resolvido agora da melhor forma e mais alinhado com o PS5". This proposal
reopens what `sdk/PROPOSAL-direct-memory-placement.md` (amendment "the GTT ceiling", 2026-11-23)
left for later: its 1D (the pool's form) and the image's footprint, together with its step 2
(the small carve-out and the raised GTT ceiling), as one definitive design. No SDK header
changes: the work is inside Ariel's libkernel and the image; it reverses recorded decisions
(`docs/DECISIONS.md` 2026-11-23, "1D: not now") and needs a CMOS change, so it is proposed first
(`docs/SESSION-CONTROL.md` 2.6).

## Why

Title D takes about 150 s from start to its first flip on a warm run. The run reads 0 bytes from
storage; the time is the title's own CPU in its loader thread, shifting containers whose arrays
all lie in VRAM BOs (`research/title-d-load-profile.md`, runs `prof1`, `prof3`). The CPU reads
VRAM at 107 MB/s and GTT at 13,607 MB/s (`20261108-165953-system`). At 230 s, 3,902 of title D's
8,031 MiB of direct memory were in VRAM (`sdk/PROPOSAL-direct-memory-placement.md`, "M1 and M2,
measured 2026-11-24"). The cause is the board's split, not its hardware: VRAM and GTT are the same
GDDR6 chips; the 6 GiB carve-out is mapped to the CPU write-combined, system pages cached.

## How the PS5 solves it, and what we lack

- **The console:** one pool of direct memory reserved for the game, addressed by physical
  offset; the game allocates offsets in it and maps them; the CPU reads it through its caches
  (level 3: `sdk/PROPOSAL-direct-memory-placement.md` Facts; AnyPS5 6c1efc7
  `DirectMemory.cpp:331-342` backs the whole pool with one memory file of 13,824 MiB,
  `DirectMemory.hpp:10`).
- **What we lack:** (a) enough CPU-cached memory: GTT is capped at half of the RAM outside the
  carve-out, 4,824 MiB; (b) a pool: Ariel makes one set of BOs per allocation, 16,198 live BOs in
  title D's run, so the offset is an index only and a map across two allocations is refused;
  (c) room: the title is told 9,453 MiB, not 13,824, and 936 MiB were in use outside GTT under
  title D, against the 480 MiB the console's figure would leave.

## Facts

Kernel lines at linux v6.18.62 (the board's kernel), read 2026-11-24 from the stable tree.

| Fact | Level, source |
|---|---|
| A CPU mapping of a GTT BO without `CPU_GTT_USWC` is write-back (cached); a VRAM BO is write-combined (cached only with XGMI to the CPU, not this board); a `CPU_GTT_USWC` GTT BO is write-combined | `amdgpu_ttm.c:1162-1165`; `amdgpu_vram_mgr.c:608-611`; `ttm_bo_util.c:302-310`; `ttm_module.c:62-75` |
| One GTT BO must be strictly smaller than the GTT manager's size, else the creation is `-ENOMEM`; the ioctl adds no other size check | `amdgpu_object.c:561-589` (called at 668); `amdgpu_gem.c:413-470` |
| The GTT size is `ttm.pages_limit` (default half of the RAM), capped to the RAM on an APU; `amdgpu.gttsize` (deprecated) overrides it | `amdgpu_ttm.c:2068-2095`; `ttm_device.c:90-99`; `ttm_tt.c:478-479` |
| A GTT BO gets all its pages when it is created | `ttm_bo.c:136-148` (the earlier amendment's Facts) |
| Scanout from GTT needs the BO flagged `CPU_GTT_USWC` and the display's `gpu_vm_support`; for display IP 2.0.3 that is only with `amdgpu.sg_display=1`, for other APU IPs on by default. DC drives these ids as DCN 2.01; whether the board's discovery table says 2.0.3 is **not settled by the code** (board read: `/sys/class/drm/card*/device/ip_discovery/`) | `amdgpu_display.c:573-577`; `amdgpu_dm.c:2003-2011`; `amdgpu_drv.c:238`, `1001-1002`; `dc_resource.c:165-175`; `amdgpu_device.c:2150-2153` |
| Ariel today: `make_backing()` makes ceil(len / 512 MiB) BOs per allocation, placed one by one by `place_of()`; blocks cut from it share it and its BOs are freed with the last block; `map_direct()` refuses a range over two allocations ("spanning several: not supported yet"); `ariel_direct_to_vram()` moves a whole piece (up to 512 MiB) to a new VRAM BO and remaps every view at the same address | `system/libs/kernel_direct.c:51`, `239-267`, `274-291`, `759-767`, `1493-1560` |
| The CMOS carve-out goes as low as 512 MB; 2,048 is reported not to boot | `docs/BOARD-FACTS/community-and-milestones.md`, "The memory split" |
| M1 / M2 (2026-11-24, run `m12a`): the launcher idle uses 544 MiB outside GTT and 214 MiB of VRAM; under title D at 230 s, 936 MiB outside GTT | `sdk/PROPOSAL-direct-memory-placement.md`, "M1 and M2" |

## Options

Item 1, the memory split (from the earlier amendment, unchanged in substance).

- **1C: the small carve-out (512 or 1,024 MB) with `ttm.pages_limit` raised**, so nearly all
  of the 16 GiB is cached GTT and VRAM holds the scanout buffers. The values come from the
  third M2 moment (title A on the screen) and item 3. The only form in which title D's 8 GiB is
  all cached (1B alone leaves about 300 MiB in VRAM).

Item 2, the pool's form.

- **2A: one pool made when the title starts, addressed by offset.** At the first direct
  allocation (or at the process start) Ariel creates the backing of the whole direct size the
  title is told: one GTT BO when it fits under the GTT size (with 1C it does), else one GTT BO
  for the low offsets and one VRAM BO for the rest, the edge chosen by 1A's count once. An
  allocation is then only an offset range (first fit, as today); a map is the pool's BO at
  `bo_off` = the offset; a map across allocations is allowed, as on the console; a release
  returns the offsets to the pool, not the pages to the host. The memory is the title's from its
  start to its end, as the console's game budget is. The display move: the registered buffer's
  range is given its own VRAM BO, copied, and every view of that range remapped at the same
  address (what `ariel_direct_to_vram()` does today, for the range instead of a 512 MiB piece).
  Cost: the whole pool's RAM is taken at start (all pages at creation), so the told size MUST be
  what the host can hold with a title running (item 3); the creation time of a ~12 GiB BO is not
  measured. Two views of the same offset cannot diverge after the move: the moved range is an
  overlay of the offset space (offsets -> its VRAM BO), so every view of it, present or later,
  is remapped to the overlay (settled while writing the S1 brief, 2026-11-24).
- **2B: fixed 512 MiB chunks of the offset space, made at first use** (the earlier 1D). The
  same addressing as 2A; pages are taken chunk by chunk and an empty chunk can go back to the
  host. Further from the console (the pool grows), more code (a chunk table, chunk release).
- **2C: keep one BO set per allocation** (today). Rejected: the offset stays an index, maps
  across allocations stay refused, 16,198 BOs.

Item 3, the room the title is told.

- **3A: measure the 936 MiB and reduce Ariel's part, then size `ttm.pages_limit` and the told
  size from it.** A board read under title D: per process `Pss` / `Rss` (`/proc/<pid>/smaps_rollup`),
  `Slab`, `Shmem`, `KernelStack`, `PageTables` of `/proc/meminfo`. Ariel's own share (flexible
  memory without GPU bits, its tables, its threads, the SDK heaps) is then cut where it can be.
  The told size is min(13,824 MiB, what the pool can back with that footprint and a floor); the
  floor is a figure to decide with the breakdown in hand (no source for one).
- **3B: tell 13,824 MiB now.** Rejected: with 936 MiB outside GTT the host would run out of RAM
  with no swap (the OOM killer, not an error code to the title).

Item 4, scanout from GTT (the display buffers in the pool itself, as on the console).

- **4A: no; scanout stays in VRAM**, in the small carve-out. The carve-out cannot go below 512
  MB, so moving scanout to GTT frees nothing; GTT scanout needs `amdgpu.sg_display=1` if the
  board's display IP is 2.0.3 (unsettled) and a write-combined BO, so the buffer would still be
  its own BO, as in 2A's display move.
- **4B: yes**, when a board read shows the IP and a scanout test passes. Not recommended now:
  no gain while the carve-out has a floor.

## Recommendation

**1C + 2A + 3A, with 4A**, in this order, each step testable alone:

1. **S1, the pool (2A), offline.** `kernel_direct.c`: the pool, allocations as offset ranges,
   maps by offset (across allocations), the display range move; `test_kmem` with the fake GPU:
   one creation for the pool, a map across two allocations reads the bytes of both (control:
   today's code refuses it), a release keeps the pool, the display range moved at the same
   address, a later map of a moved range uses the overlay; `test_direct` on the board (gfx-ok, no
   screen). At today's split the pool is two BOs (GTT, then VRAM), so title D's load is not yet
   faster; the step is correct alone.
2. **S2, the reads (author's session):** the third M2 moment (title A on the screen), the
   display IP version, and item 3's breakdown under title D (headless, no sudo).
3. **S3, item 3's cuts** of Ariel's own footprint, from S2's breakdown.
4. **S4, 1C (author-run):** the earlier amendment's T1-T6, with the values from S2 and S3.
5. **Acceptance of the whole:** title D, warm, with no direct memory in VRAM (no `direct
   placement` line to VRAM, the pool one GTT BO) and its time to the first flip measured against
   today's ~150 s; title A's menu at the 2026-11-08 figure (about 600 flips per 10 s); no kernel
   log line; `make -C system check` passes.

## To decide

1. **2A (one pool at start)** as the form, or 2B (chunks at first use)?
2. **3A**: measure, cut Ariel's footprint, then size the told figure and the floor from it?
3. **4A**: scanout stays in VRAM (the board's display IP read only for the record)?
4. The order S1 to S4, S1 now (offline), S2 when you are at the board?

## S1: the pool, implemented 2026-11-24

`system/libs/kernel_direct.c`. The pool is made at the first direct allocation for all of
[0, the direct size told): GTT for the low offsets (the room: `gtt.usable_heap_size` less the
flexible budget less `gtt.heap_usage`, rounded down to 64 KiB), VRAM for the rest (with room in
VRAM and in `cpu_accessible_vram`, the BOs being `CPU_ACCESS_REQUIRED`); each heap's part in the
fewest BOs strictly smaller than the heap's `total_heap_size` (`amdgpu_object.c:561-589`). One
line: `[memory] direct pool: <total> MiB = GTT <a> MiB + VRAM <b> MiB, <n> BO(s), made in <ms>
ms`. The heaps unable to back it, or the query failing: no BO, the allocation ENOMEM with a line
naming both heaps, a later allocation asks again. An allocation is an offset range (first fit as
before); a map must lie in allocated offsets (adjacent allocations count as one; a gap keeps
ENOMEM) and makes one record per pool BO or overlay it crosses; a release never frees a pool BO
and frees an overlay once none of its offsets is allocated. The display move makes an overlay of
the registered range widened to 64 KiB, copies it, cuts the views at its edges (VirtualQuery
still reports one mapping) and remaps them at the same addresses; later maps use it; a range
already in the pool's VRAM part answers "already VRAM"; one overlapping an earlier overlay is -1
with a line.

**Reused pages are zeroed when allocated again**, a fact settled while implementing. The old
code gave each allocation a new BO, which the kernel hands out zeroed; a pool keeps a released
range's bytes. Nothing documents the console. The references: AnyPS5 6c1efc7 zeroes pages used
before at allocation, never-used pages left alone (`DirectMemory.cpp:347-365`
`ZeroReusedPhysical`, from `PhysicalBacking` :441; map and release do not clear, `Export.cpp:295`,
`367`); shadPS4 (main 5c3b6910) does not zero direct memory (`src/core/memory.cpp:248`, `287-385`;
only flexible memory, `1002-1004`); Kyty 4733b7e gets fresh host pages at each map
(`Memory.cpp:691-737`). Ariel follows AnyPS5, whose single backing is this pool's model, and the
safe side: no title loses zeroed memory it had before. Level: emulator only. A per-16 KiB "used"
bitmap; the zeroing goes through a temporary CPU view of the backing BO; a view refused makes the
allocation ENOMEM with a line, nothing allocated. (Since 2026-12-02 the view is made once per BO
and kept, not per clear: the board measured 104 of an allocation's 116 us in the per-clear view;
`kernel_direct.c` `pool_zero_reused`, `TODO/part3-storage-coverage-title-e.md`.)

Tests: `test_kmem` 312 checks, 0 bad (278 before the zeroing, 208 before S1). Case 10 in six
forked children, each with its own pool (10a: one creation per pool BO and none for 100 more
allocations, the GTT/VRAM split, a map across two allocations both ways, a map across the
heaps' edge, reallocation with no BO, the gap refused; 10b: both heaps short or the query failing;
10c: another user's GTT subtracted; 10d: control, the usage hidden, the fake counts the GTT
overflow; 10e: a part equal to a heap split in two BOs; 10f: the display move; 10g: the zeroing).
Cases 2, 5c, 5d changed to the pool's terms; 8a-8k removed, what still applies is in case 10.
Controls: against the 2026-11-24 21:45 commit's `kernel_direct.c` 51 of 312 fail; with the `memset` removed 6 fail.
`make -C system check` exits 0. On the board: `test_direct` 51 checks, 0 bad, kernel log empty
(`20261125-011515-system`, commit of 2026-11-24 22:11; the pool 9,463 MiB = GTT 4,340 + VRAM 5,123, 2 BOs,
made in 324 ms). Title D headless 240 s (run `pool1`, against `prof1`): the same 286 distinct
calls, no refused line, dmesg empty; the pool 9,453 MiB = GTT 4,133 + VRAM 5,320 in 311 ms; 27,612
of its 28,077 allocations lie in the VRAM part, so the first flip came at 155 s (160 before), as
expected until S4.

Review gate: PASS (a separate agent, 2026-11-24). Open, recorded by the review:
- **GTT users after the pool** (module images loaded later by `ariel_gpu_image`, the SDK's heaps,
  another client) have only the flexible budget's 448 MiB of margin; past it the kernel refuses the
  title's submissions (-12). Title D did not reach it. S4's raised ceiling sizes that margin from
  S2's figures; until then it is a named risk, not a measured one.
- A map record across allocations of different memory types reports the first one's type to
  `sceKernelVirtualQuery`; no source says what the console reports.
- Titles A, B, E and F not rerun with the pool; the display overlay seen on the board only by
  `test_direct` (title D registers no display buffer in 240 s). Title A is S2's screen session.

## S2: the reads, 2026-11-24 (title D part)

Run `s2a` (`private/work/titleD/board/m3.sh`; the launcher idle, then title D headless at 230 s
of 240, before S1's pool; ArielOS, no sudo, no screen). Figures in MiB.

- **The display IP is 2.0.3** (`ip_discovery/die/0/DMU/0`): GTT scanout would need
  `amdgpu.sg_display=1` (`amdgpu_dm.c:2003-2011`). Item 4A holds.
- **Outside GTT under title D: 806** (`MemTotal` 9,667 - `MemAvailable` 4,493 - `gtt_used`
  4,368; 936 in `m12a`). Of it, by `/proc/meminfo` and each process's `smaps_rollup`:
  - `AnonPages` 470: `ariel-run` 307 (`Pss_Anon`: the title's flexible memory without GPU bits,
    its heaps and Ariel's own, not separable here), the launcher 162 (the same with no title
    open: 162 of the idle `AnonPages` 163), the rest under 2 (dropbear, sh, init, mdev, udhcpc);
  - `Slab` 105 (`SUnreclaim` 90; 33 idle), `Shmem` 54, `VmallocUsed` 24, `KernelStack` 6,
    `PageTables` 6, `Percpu` 3;
  - `Cached` 1,345 (70 idle): the title's files; reclaimable, counted in `MemAvailable`.
- So the system's own part is the launcher's 162 and about 200 of the kernel's; the title's
  process is 307, the console's own game budget would hold its flexible part. Nothing of Ariel
  stands out to cut before the title A moment is read; S3 looks at the launcher's 162 and at
  `ariel-run`'s own part with that moment in hand.
- VRAM at 230 s: 2,110 (`m12a`: 4,097 at the same time; the placement depends on the run's
  order). After the run 562, released some seconds later, as `m12a` saw.
- Still open: title A in its menu on the screen (the author's session), for M2's peak.

## S2: the title A moment, 2026-11-24 (the author's screen session, with S1's pool)

`ariel hot` from this worktree (commit of 2026-11-24), title A from the launcher, 350 s, closed by the
author from its first level: no trap, 20,497 command buffers and 20,496 flips (58.6 per second
over the session, loads included), the kernel log only the known "DTM TA is not initialized" at
the modesets. The pool: 9,453 MiB = GTT 4,290 + VRAM 5,162 in 318 ms; all 234 of title A's
allocations in the GTT part; its three display buffers (8,640 KiB each) moved to VRAM overlays.
In the menu one command buffer every 16.7 ms. The author noticed a slow start: the title had
read 2,511 MiB from storage (`read_bytes`; the first run since the boot, the package on USB),
the page cache grew from 1,477 to 3,941 MiB; the pool's creation took 318 ms. Not separated
further (no `--profile` under the launcher).

Snapshot in the menu (`private/work/titleD/board/snap.sh`, `snap-20261124-amenu`), MiB:
`MemTotal` 9,667, `MemAvailable` 4,421, `gtt_used` 4,462: **outside GTT 784** (title D: 806,
936). `vram_used` 5,400, of which the pool's unused VRAM part 5,162; **what must be in VRAM:
the launcher's 192 + the display overlays 25 + the kernel's about 21** (230 idle less the
launcher's 209 then), about 240 MiB.

**M2's answer: 512 MB.** Usable VRAM about 477 MiB (the kernel keeps about 35 today) against
about 240 needed; with the small VRAM the told size's formula puts no direct memory in VRAM
(the VRAM part = told - the GTT room < 0).

## S4: the told size (option A, approved 2026-11-24)

The title is told **min(13,824 MiB, what the board can back at start)**, the console's figure
(AnyPS5 6c1efc7 `DirectMemory.hpp:10-11`, level 3) replacing the 2026-11-07 formula (VRAM usable
+ GTT usable - 448 - Ariel's 1,024 reserve). What can be backed is read, not reserved by a guess:

- GTT part: min(`gtt.usable_heap_size` - `gtt.heap_usage`, `MemAvailable` - the RAM floor) - the
  flexible budget (448);
- VRAM part: `vram.usable_heap_size` - `vram.heap_usage` - the display reserve;
- the pool (S1) applies the same floor when it is made, so it never pins more GTT than the told
  size was computed with.

Two of Ariel's figures, derived from S2 and checked by T5 / T6 (no source gives them):
- **RAM floor 512 MiB**: what stays free outside GTT for the title's own process and the page
  cache. Title D's process held 307 MiB (`Pss_Anon`, run `s2a`) and the kernel's slab grew by
  72; rounded up to 512 for the page cache. T6 reads `MemAvailable` under title D and the kernel
  log (no OOM killer).
- **Display reserve 128 MiB** of VRAM: four 3840x2160 buffers of 4 bytes (31.6 MiB each); title A
  registered three 1080p buffers (25 MiB). T5 checks that title A's buffers still move to VRAM.

Expected on the board: at today's carve-out with T1's ceiling, about 13,459 MiB (VRAM room 5,751
+ GTT room 7,708); with the 512 MB carve-out and `ttm.pages_limit` sized for it, 13,824.

## S4: T1, T2 and the page cache (2026-11-24)

- **T1 passed** (the image of the 2026-11-24 commit, `ariel sync --reboot` by the author): `/proc/cmdline` holds
  `ttm.pages_limit=2097152`, the parameter reads 2097152, `mem_info_gtt_total` 8,589,934,592
  ("8192M of GTT memory ready"), the launcher on the screen.
- **T2, title D headless 240 s** (run `t2`, `--profile`, still the 2026-11-07 told-size formula):
  told 12,821 MiB, the pool GTT 7,500 + VRAM 5,320 in 567 ms; **all 32,418 allocations in GTT;
  the first flip at 60 s** (155-160 s in `pool1` / `prof1`). At about 70 s the title stopped on
  a missing import, `libkernel:qBDmpCyGssE` (name not known), a named trap past where it reached
  in 240 s before: the next item of the track. dmesg: three stack-depth notes only.
- **The page cache, a cost of 2A seen on title A** (the author: a slow start to the splash and
  the menu). After T1's reboot the title read 2,910 MiB from storage (its package on a USB drive)
  while the pool held 7,658 MiB of GTT and the title allocated only 1,887 MiB of it: the page
  cache had 1,125 MiB, 110 MiB free, so the title's files no longer fit and every open reads
  them again. Before 2A only what a title allocated was held (3,941 MiB of cache in S2's title A
  session). The console reads its SSD each time and keeps no file cache in the game's memory.
  2B (chunks at first use) would leave the unused budget to the cache; **the author kept 2A**
  (2026-11-24: "Vamos prosseguir com o 2A, o dispositivo USB é apenas para testes, futuramente
  usaremos o SSD da placa"): titles move to the board's SSD, where a cold read costs little.

**Option A implemented 2026-11-25** (`system/libs/kernel_memory.c`, `kernel_direct.c`
`pool_make()`, `process.h`): the told size as above, the `[memory]` line naming the heaps' usable
and used figures, `MemAvailable` less the floor, the display reserve and whether the 13,824 cap or
the board bounded it; the pool's GTT room also bounded by `MemAvailable` less the floor and the
flexible budget at the moment it is made, and its VRAM part leaving the display reserve to the
overlays. `test_kmem` 332 checks, 0 bad: case 1 rewritten (the board today 13,459 MiB, the 512 MB
carve-out capped at 13,824, `MemAvailable` bounding the GTT part, no underflow), case 10h (the
pool bounded by `MemAvailable`; VRAM holding the part but not the reserve: ENOMEM). Case 10e's
split into two BOs cannot arise with the kernel's figures any more (a part is at most the usable
size less the flexible budget or the display reserve); the fake reports a smaller manager to keep
that path tested. Controls: the 2026-11-24 commit's `kernel_memory.c` 10 bad, its `kernel_direct.c` 6 bad (the review's count; 4 was written first);
the pool without the display reserve 2 bad. `make -C system check` exits 0.

**Review of the 2026-11-25 commit: FAIL, fixed 2026-11-25.** The told size was computed at start and the pool
made at the first allocation; between them `ariel-run` makes the title's module images in GTT
(`system/loader/ariel_run.c`, `ariel_gpu_image`), so the pool would have been short by their size
and the first allocation ENOMEM inside the told size (G1). Also the told size rounded to 16 KiB
and the pool to 64 KiB. The fix, the console's model (the budget exists from the process's start,
told == backed): `pool_make()` computes the size itself from the figures of that moment with the
same `ariel_direct_size_of()` and backs exactly it, both parts rounded to 64 KiB; `ariel-run`
makes the pool by `ariel_direct_pool_init()` after the images and before any title code (failure
ends the run with a named line); `sceKernelGetDirectMemorySize` and
`sceKernelAvailableDirectMemorySize` make it first if a program reads them before any
allocation. `ariel_memory_init` logs a provisional figure. `test_kmem` 359 checks, 0 bad (10i: GTT
grows after the start, the pool backs and tells the smaller size, its last 16 KiB allocate;
10j: the size read before any allocation makes the pool, 0 when there is no room; 10f: a display
move into the reserve with the pool's VRAM part full; case 1: the 64 KiB rounding). Controls
against the 2026-11-25 commit: 17 checks catch the defects (case 1 6, 10i 8, 10j 3).

**Board and second review, 2026-11-25.** Title D headless 240 s with the 2026-11-25 commit (run `a1`, a cold
page cache after a power-off): the start's provisional 13,460 MiB, the pool fixed at 13,252 MiB +
512 KiB (GTT 7,500 + VRAM 5,751) in 566 ms, before the title's three `GetDirectMemorySize`
calls; the 208 MiB between them are the module images made in GTT, the drift the review found.
All 34,116 allocations in GTT, the first flip at 60 s with about 2 GB read from storage, the same
trap as `t2` (`qBDmpCyGssE`), no refused line, dmesg stack-depth notes only. Review gate:
**PASS** (a separate agent). Open, from the review: the display reserve and the RAM floor not yet
used on the board (T5, T6); the 13,824 cap reached only in the unit tests until T4; Ariel's own
heaps made after the pool (1 MiB of VRAM from the reserve, 4 MiB of GTT from the flexible margin)
are not counted in the told size; a CPU-visible VRAM smaller than VRAM usable would end the run
by name instead of lowering the size (the board shows full CPU access to its VRAM).

## S4: T4, the 512 MB carve-out (2026-11-25)

From ArielOS (the board boots it by itself since 2026-11-25), with the author's go-ahead. The
tool: `fanoush/bc250_memcfg` at 222420fb, read in full before use (it touches only the extended
CMOS ports 0x72 / 0x73: it reads 0x00-0xFF and, for a write, stores a signature at 0x90, a 16-bit
checksum at 0x94 over 0x96-0xAB and the UMA size in MB at 0xAA, writing back 0x96-0xA9 as read);
built static (SHA256 3a1a0e31...6a687d), kept local under `private/`.

- Read first: signature `ABL_SIGNATURE` (the firmware's own), `UMA_SIZE=6144`, `ClockSpeed=1750`,
  sane timings; the checksum 0x0410 equals the sum of 0x96-0xAB as read, so the tool's checksum is
  the firmware's.
- Written `UMA_SIZE 512`, read back: 0xAA-0xAB `00 02`, checksum 0x03FA (1,040 - 24 + 2),
  signature `LINUX_TOOL_SIGNATURE`, the timing bytes unchanged.
- After the reboot (the `ttm.pages_limit=3670016` of the 2026-11-25 image): "512M of VRAM memory ready",
  "14336M of GTT memory ready", `MemTotal` 15,211 MiB, `MemAvailable` 14,800 MiB, VRAM used 230
  MiB with the launcher; `first-boot-check.py --target board`: 0 failures (vram_total 512 MiB).
  Not judged: ten "ACPI BIOS Error (bug): Could not resolve symbol [\_PR.C00n]" lines at 2.2 s,
  not recorded in the docs before (no earlier log of this image to compare with).
- With T1's image at the 6 GiB carve-out the kernel had capped the 14,336 MiB ceiling to the RAM
  ("9648M of GTT memory ready"), as `amdgpu_ttm.c:2068-2095` says for an APU.

Next: T5 (title A on the screen, the author) and T6 (title D headless).

## S4: T5 and T6, and the end of the work (2026-11-25)

- **T5, title A on the screen** (the author, from the launcher; image of 2026-11-25): the pool fixed at
  13,697 MiB (GTT 13,555 + VRAM 141) in 1,024 ms, bounded by `MemAvailable` less the floor (the
  start's 13,779 less what came between); all 293 allocations in GTT; its three display buffers
  moved to VRAM overlays. 260 s, closed by the system, no trap: 14,686 flips, the last 960 at 59.7
  fps (screen time p50 16.67 ms, p99 16.68), the title's GPU time per frame p50 1.57 ms: **the GPU
  reading the title's memory through GTT shows no cost** at this load (the first look at the
  texture and render-target paths over GTT). In the menu: `MemAvailable` 642 MiB, the page cache
  680, VRAM used 378 of 512. At the close one `[error] the atomic flip: No such file or
  directory`, right after the system revoked the title's display lease (a last flip without the
  display). Kernel log: the known "DTM TA" line and stack-depth notes.
- **T6, title D headless** (runs `t6` 240 s and `t6b` with a snapshot at about 70 s): told 13,324
  MiB (`t6`; GTT 13,194 + VRAM 130), all 36,170 allocations in GTT, the first flip at 70 s with
  about 2.3 GB read from the USB drive, the same trap `qBDmpCyGssE`, no refused line, dmesg empty
  (no OOM killer). Under the load: `MemAvailable` 855 MiB, `MemFree` 104, the page cache 937,
  `AnonPages` 500, GTT used 13,437, VRAM 364: **the 512 MiB floor holds**.
- **S3, the cuts: none made.** S2's breakdown left nothing of Ariel's own to cut: the launcher's
  162-192 MiB belong to the UI track's process, and `ariel-run`'s 307 MiB are mostly the title's.
- **What stays in VRAM**: the top 130-141 MiB of the direct offsets (the VRAM room above the
  display reserve), read uncached by the CPU; no title allocation reached them in these runs.

**Status: S1-S4 done 2026-11-25.** The deviation "direct memory past the GTT's edge is VRAM"
(`docs/PS5-ALIGNMENT.md`) is closed but for that top slice.

## Note of 2026-12-02: the memory log's rule and the phase timers (S0 + S1 of the churn work)

Titles D and E churn direct memory: in the author's session of title E (about 10,000 live
entries) sceKernelAllocateMainDirectMemory ran 179,059 times at 110 us on average,
sceKernelMapDirectMemory 176,475 at 84.9, sceKernelReserveVirtualRange 177,498 at 72.6 and
sceKernelReleaseDirectMemory 179,168 at 60.4: about 58 s, all under the memory lock the GPU
submission worker also takes, at up to 5,000-8,000 calls a second in bursts. Almost every call
printed one `[memory]` line, a write(2) under that lock (stdout is line-buffered by `ariel-run`).
Not a console behaviour: Ariel's own diagnostics. Now (`system/libs/kernel_direct.c`):

- **The log rule** (modelled on `ARIEL_CALL_CAPPED`, `system/libs/process.h`): the routine success
  lines (allocate, map, the fixed map over memory in use, release, reserve, reserve over memory in
  use, munmap) are printed for the first 256 of each kind, then counted. One aggregate line a
  second, checked at the end of a call that sees the second has passed (no thread):
  `[memory] 1 s: N allocate (X MiB), N map (k over memory in use), N release (k cut), N reserve
  (k over memory in use), N munmap; live B blocks / M mappings / R reservations; t=, lock wait, held`
  (2026-12-04: the window's time, lock wait by thread, time held by phase; `test_kmem` 13w, m23);
  the last at the run's end (`ariel_direct_report`); no largest free gap (a scan). Errors, refusals,
  ENOMEM / EAGAIN, a moved BO freed, quarantine, stops, full tables never capped. `ARIEL_MEMORY_LOG=all` prints
  every line. The lines formatted under the lock are written after the outermost unlock, in
  order per thread. A fault or a stop on the thread holding the lock writes its kept lines first
  (trap.c, `ariel_direct_log_flush_signal`: write(2) only, async-signal safe); one on another
  thread drops them (2 KiB at most), and those exits print no last aggregate. The summary takes
  the lock only if it frees within 10 ms, else says the memory report was skipped (a title
  thread may hold it and never return); the TSC's rate is measured outside the lock.
- **The phase timers**: each of the five calls charges its TSC ticks to lock wait, lookups (the
  tables' scans and moves, the address search), clear (`pool_zero_reused`), kernel (the host's
  mmap / mremap / munmap, libdrm's VA manager, the GPU VM ioctl), log (formatting, and the write
  after the unlock) and the rest; one rdtsc per phase switch, no system call. The rate is
  calibrated against CLOCK_MONOTONIC over the run (first timed call to the summary; a span under
  10 ms is measured again over 10 ms). The summary prints the average microseconds per call and
  phase and the switches per call. Cost: 3 to 10 switches per call in `test_kmem` 13a plus three
  reads at the call's edges; one switch measured 7.5-8.3 ns on the development PC (i7-7700K, 10^7
  switches, three runs), so about 0.1 us a call: kept in the release build (the bar was 0.2 us).
  Not measured on the board's Zen 2.
- **The overlay loop** of a release tests whether a moved range meets the released one before it
  scans the blocks (it scanned them for every moved range first); no behaviour change.

Tests: `test_kmem` case 13 (13a the cap, the counts, the aggregates, an error after the cap; 13b
`ARIEL_MEMORY_LOG=all`; 13o the overlay loop); controls test_kmem_m8 (no cap), m9 (an error line
capped), m10 (the overlay range test inverted), each failing in make check. Review fixes the same
day: 13p (the lines kept under the lock: written at the unlock, nested at the outermost one, past
the 2 KiB buffer in order; control m11, each line written at once), 13s (a fault and a stop holding
the lock write the kept lines first, another thread's flush writes nothing; control: the handler
without the flush loses the line); 13a's per-second line matched as `[memory] <digits> s: `; the
phase table says when /proc/cpuinfo lacks constant_tsc or nonstop_tsc. Second review: g_mem's
sections are bracketed by `ariel_defer_begin/end` (a raised exception is delivered after the unlock,
not to a title handler inside a memory call), and a kept line is formatted on the stack and appended
only if it fits (13r, a re-entry between format and append; control m12, the old in-place format);
controls m13 (the overflow flush keeping its lines, 13p (c)) and m14 (the signal flush without its
owner check, 13s); test_trap 9 checks trap.c's flush comes before its own lines.

## Note of 2026-12-02: S2, the ordered tree (built, review pending; not used yet)

The design for the tables (`g_blocks`, `g_maps`, `g_resv`, linear arrays today) is FreeBSD's
`vm_map` (`sys/vm/vm_map.c`, the FreeBSD kernel the PS5's is based on): the entries ordered by
address in a binary tree, each carrying the free gap before it and the largest gap in its subtree
(`max_free`), so a first fit descends left first and skips any subtree whose `max_free` is too
small. The PS5's own allocator structure is not documented anywhere we have. **Deviation from
FreeBSD:** `vm_map` balances by splaying (amortised O(log n), a lookup rewrites the tree); Ariel's
tree is red-black (`system/libs/kd_rbtree.h`): every operation worst-case O(log n), height at most
2 log2(n + 1), and a lookup writes nothing. Intrusive (the node in the caller's entry, the entries
from fixed pools, no allocation), the caller descends with its own comparisons and links; an
augmentation callback re-run on every node whose subtree changed (the contract is in the header).
`system/test_rbtree` (make check): 10^6 random operations against a sorted array, the live count
swept to 20,000, the order, the red-black invariants and the augmented fields checked every 1,000;
first fit with alignment by division agreeing with `alloc_direct`'s loop; the cost counted in node
visits at n = 1,000 and 16,000 (worst insert 48 / 60, erase 48 / 61, first fit 29 / 38; an
empirical bound of 12 log2 n, the proven worst about 12 log2(n + 1) + 12; ratios 1.25-1.31).
Controls 1-7 (no augment after a rotation, erase's successor path, a recolour, a full-walk first
fit, no walk when the successor is the right child, the rotation's augments in the wrong order, an
insert augmenting the whole tree) each fail. Not wired into `kernel_direct.c` yet (S3).

Open for S3 (the review of 2026-12-03):

- **Coarse alignment.** Every alignment above 16 KiB, not only 2 MiB, can make the first fit
  enter subtrees whose gaps are long enough but hold no aligned start: not bounded by log n. Each
  node is visited at most once, so the worst is about n + h visits, never worse than the linear
  loop (2 MiB in the random run: the tree's mean 498 visits, max 8,255, at up to 20,000 live; the
  linear loop's mean index 3,857-5,283, the reviewer's measurement). FreeBSD over-searches for
  `max_free >= len + a - 16 KiB` (a gap that always fits); that can skip an earlier aligned fit
  and so changes the address returned: an option to decide, not adopted.
- **The virtual-address side.** mmap with MAP_ALIGNED_SUPER asks for 2 MiB
  (`kernel_direct.c`, `P_ALIGNED_SUPER`, about line 2698), and `choose_va` (about lines
  1332-1374) searches the union of the mappings, the reservations, the low guard and the hole.
  A `max_free` tree per table does not give a first fit over that union (a gap in one table can
  be taken in the other), so S3 needs one tree of busy VA ranges or another design.
- **A pre-existing overflow in `alloc_direct`** (about lines 848-856, not changed here): with
  len 0xFFFFFFFFFFFFC000, `cand + len` wraps and passes the limit test; with a huge alignment,
  `align_up` wraps to 0. S3 must reject len > lim and a wrapping `align_up` at entry, with
  checks.

## Note of 2026-12-03: S3, the allocations on the tree (built, review pending)

The direct side only: `kernel_direct.c`'s table of allocations (`g_blocks`, a sorted array of
65,536) is now the ordered tree of S2 (`system/libs/kd_blocks.h`, on `kd_rbtree.h`), keyed by
offset, its nodes from a fixed pool of 65,536 (handed out in order, then a free list; the full
table's ENOMEM and its message unchanged; 80 bytes a node, 5 MiB of zero pages until used).
Augmented as in `test_rbtree`: the gap to the predecessor (from offset 0 for the first), max_free,
max_end. Every walk of the blocks goes through it: the first fit (alloc_direct), the coverage of a
map (map_direct) and of a checked release, the type per mapping record, sceKernelDirectMemoryQuery
(FIND_NEXT included), sceKernelAvailableDirectMemorySize, the release's cut count, cuts and removal,
and the overlay loop's test; each O(log n + k), k the blocks the call touches (Available: the gaps
that beat the best so far). The mapping records, the reservations and the VA side (`choose_va`)
are unchanged (S4 / S5). Titles D and E both run this code.

- **Semantics kept:** the lowest multiple of the alignment (by division: any multiple of 16 KiB) at
  or above start in free space with c + len <= min(end, direct size); errors in the same order
  (EINVAL, the pool's ENOMEM, EAGAIN, the full table's ENOMEM, the clear's ENOMEM); blocks never
  merged; release's EINVAL / ENOENT and its skipping of free pages. Coarse alignment keeps the
  exact first fit (FreeBSD's over-search is not adopted: it changes the offset returned).
- **The overflow fixed:** a len above the limit and a start whose alignment wraps past 2^64 are
  EAGAIN at entry; inside the search a wrapping alignment is a candidate past the limit and the
  test is c <= lim - len. EAGAIN, not EINVAL, because the old code's EINVAL is for the form of the
  arguments (sign, zero, page multiples) and an impossible well-formed request reached its EAGAIN
  (cand + len > lim) whenever the arithmetic did not wrap.
- **Tests:** `system/test_kd_blocks` (make check) keeps the array's code verbatim as a test-only
  reference (`system/libs/kd_linear.h`) and drives 10^6 seeded random allocate / release / query /
  available operations and lookups through both, the live count swept to 10,000: every result
  identical; the dumps, the red-black invariants and the augments checked every 1,000 operations;
  a table of 64 for the full table's errors; the cost in node visits at 1k / 16k live blocks
  (worst allocate 78 / 112, release 228 / 332, query 23 / 34; ratios 1.44, 1.46, 1.48). First fit
  visits (mean / max, live up to 9,639): 16 KiB 13.8 / 40, powers of two from 32 KiB 45.7 / 2,586,
  non-powers (48 KiB, ...) 31.4 / 1,419, 2 MiB and coarser 450.3 / 7,720. Controls: the search
  ignoring start, alignment by mask, the successor's gap left on remove, the first fit as a walk,
  the overflow guard removed, each failing. `test_kmem` case 14 (the real calls: a 48 KiB and
  64 KiB alignment, an unaligned start, FIND_NEXT, Available, the overflow; control m17).
  Not measured: the board (the phase table's "lookups" still times the tree's walks).
- **S4a (2026-12-03), map placement over mappings:** a fixed flexible map inside a reservation now
  unmaps the mappings it covers first, as `map_direct` (ENOMEM with 0x80), the reservations kept;
  names die with their mappings.
  `choose_va` is unchanged; `test_kmem` case 15 (`research/libkernel-spec/memory-map.md`).

## Note of 2026-12-03: S4, the mapping records on trees (landed, review PASS)

`g_maps` and its index `g_by_va` are now `system/libs/kd_maps.h`; detail, tests, controls: `tools/README/direct-memory-tables.md`.
