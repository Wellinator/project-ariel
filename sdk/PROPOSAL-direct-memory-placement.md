# Proposal: where a title's direct memory lives (VRAM or GTT) (2026-11-08)

Status: **approved 2026-11-08 (the author: "se for a opção A, prossiga"): item 1 A, item 2 the
measurements first.** Step 1 measured (`bench-gpumem`, `20261108-170919-system`: the CP's DMA copies
128 MiB at 31.78 GB/s VRAM->VRAM, 31.54 VRAM->GTT, 31.78 GTT->VRAM, 31.55 GTT->GTT: no loss on that
path; a shader's texture path is not measured). Step 2 (GTT scanout) skipped: the display buffers'
pieces always move to VRAM, the path already shown. Step 3 implemented (`kernel_direct.c`
`make_backing()`, `ariel_direct_to_vram()` from `videoout.c`; `test_direct` 49 checks: GTT, the
move keeps the address and the contents for the CPU and the GPU, the control refused,
`20261108-171238-system`). Headless run-a, flips per 5 s: `0 1 0 0 0 177 300 54 240` before
(`20261108-150849-system`), `121 297 300 84 94 300 300 300 300` after. Step 4, run-a-play
(`20261108-171620-system-kms`, the author: "praticamente cravado em 60 FPS"): the three display
buffers' pieces moved to VRAM and shown; 601 flips per 10 s in the menu (was 173-189); the load
from the menu to the first level took seconds instead of 30-50 s of no frame. It amends the placement rule of
`sdk/PROPOSAL-title-loader.md` option 4A ("VRAM first, GTT when VRAM is exhausted",
`system/libs/kernel_direct.c` `make_backing()`). No SDK header changes; the change is inside
Ariel's libkernel, but it reverses a recorded policy and changes what the GPU reads, so it is
proposed first.
**Amendment, the GTT ceiling: approved 2026-11-23** (the section at the end: title D's direct
memory passed what GTT holds and the kernel refused its next submission; the "VRAM when GTT is
exhausted" of option A never triggered). The target is 1C, with 1A implemented the same day
under it and 1B / 1C prepared as one author-run step; the amendment's own status line has the
detail.

## Why

On the author's screen run `20261108-164741-system-kms` title A reached its first level, but:
the menu ran at 17-19 flips/s while the splash screens ran at 60 (`[status]` lines: 590-600 flips
per 10 s at 90-100 s, 173-189 at 200-240 s); loads showed no frame for 30-50 s (no flip from 130 to
185 s and from 260 to 295 s, the main thread at 94-99 % CPU); the audio stuttered, with
"FMOD mixer thread" at 95-98 % CPU. A thin layer should not do that. The run log shows where the
time goes: all of the title's direct memory (1,802 MiB in 246 allocations) is in VRAM
(`[memory] direct ... 1 in VRAM` for every one), and the threads' stacks are in it (the mixer's
rsp 0x237fed240, the main thread's 0x21a8c6e80, both inside direct mappings).

## Facts

| Fact | Level, source |
|---|---|
| CPU speed on the board, 64 MiB, best of 5 (`system/bench_cpumem`): malloc read 13,710 MB/s, write 37,476; **VRAM BO (CPU_ACCESS_REQUIRED) read 107 MB/s**, write 38,007; GTT BO read 13,607, write 36,810; GTT USWC read 107, write 38,035. Reading VRAM is 128 times slower than reading GTT or malloc memory; writing is the same | 1, `20261108-165953-system` (`bench-cpumem`) |
| So the CPU mapping of a VRAM BO on this board is uncached for reads (write-combined), as a GTT BO with `AMDGPU_GEM_CREATE_CPU_GTT_USWC` is; a plain GTT BO is CPU-cached | 1, the measurement above; the mechanism is in linux `amdgpu_ttm.c` (`amdgpu_ttm_io_mem_reserve`, the caching of each placement), not re-read line by line for this board |
| Title A's direct mappings, by protection: 0xf3 (CPU read and write, GPU) 7 maps, 548 MiB; 0xf2 195 maps, 1,477 MiB; 0xc2 44 maps, 33 MiB. Memory types: 12 (202), 11 (44), 0 (1). The CPU reads 0xf2 memory (the stacks above are in it): the protection does not tell CPU data from GPU data | 1, `20261108-164741-system-kms` run-a-play.full.log |
| The sources give `memory_type` no meaning: AnyPS5 only stores and reports it | 1, AnyPS5 6c1efc7 `DirectMemory.cpp:419-445`, `MemoryPool.cpp:60-85`; `research/libkernel-spec/memory-model.md` open question |
| The PS5's CPU reads its unified memory through its caches | level 3, common knowledge (the PS5 is a unified-memory APU), no primary source |
| The title's display buffers are KMS framebuffers of the direct-memory BO behind them (`ariel_direct_bo_at()`); title A registers 3 buffers, each its own allocation at BO offset 0 | 1, `system/libs/videoout.c:533-544`, run log lines `display buffer N = framebuffer ...` |
| Whether DCN on this board scans out of a GTT BO | **not known**: amdgpu allows GTT scanout only on some APUs and only for USWC BOs (linux `amdgpu_display.c`, `amdgpu_display_supported_domains()`); whether the BC-250 is flagged `AMD_IS_APU` is not checked. Board test below |
| What the GPU loses reading GTT (snooped) instead of VRAM on this board | **not measured**. Board test below |

## Options

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **GTT (CPU-cached) first** for every allocation, VRAM when GTT is exhausted; at `sceVideoOutRegisterBuffers2` the system moves the blocks that hold display buffers to VRAM (copy, then the same CPU and GPU addresses remapped onto the new BO), so scanout reads the title's memory in place | The CPU sees cached memory as on the PS5; the title's addresses never change; scanout unchanged | The GPU reads textures and render targets through GTT (cost not measured yet); the move at registration is new code in `kernel_direct.c`; GTT usable is 4,811 MiB of the 9,459 MiB reported, past that new blocks fall back to VRAM (title A has 1,802 MiB) |
| B | Keep VRAM; nothing else | No change | The CPU reads at 107 MB/s: the stutter, the 17 fps menu and the frameless loads stay |
| C | Choose by `memory_type` (for example 11 to VRAM, 12 to GTT) | Simple | The sources give the types no meaning: a guess (rule 2). Title A puts its stacks in type 12, so it could only be a per-title table |

A does not need option C's guess: what must be in VRAM is known only for the display buffers, and
those are the ones the system can see.

## Plan for A

1. `system/bench_gpumem` (gfx-ok): the GPU copies 256 MiB VRAM->VRAM, GTT->VRAM, VRAM->GTT,
   GTT->GTT with `DMA_DATA` on the gfx ring (or SDMA), timed by the fence; the control is a copy of
   0 bytes. This gives the GPU's cost of option A before the title runs on it.
2. `tests/agc/scanout --gtt` (kms): a framebuffer of a GTT USWC BO and of a plain GTT BO; the CRC
   tells whether DCN shows them. If it does, the move at registration is not needed (the display
   buffers' blocks stay in GTT).
3. `kernel_direct.c`: GTT first, VRAM fallback; the move of display blocks at registration (only if
   2 says it is needed); `test_direct` extended (a block moved keeps its contents and addresses;
   the control maps the old BO and must see the move).
4. run-a headless, then run-a-play by the author: the menu's flips per 10 s, the load gaps and the
   mixer's CPU, against this run.

## To decide

1. Option A (GTT first, display blocks in VRAM)?
2. Steps 1 and 2 (the GPU's cost and GTT scanout) measured before step 3, or step 3 at once with
   the measurements after?

## Amendment: the GTT ceiling (2026-11-23)

Status: **approved 2026-11-23** (the author: "Prossiga com a abordagem mais próxima ao PS5").
The approach closest to the console is **1C** (nearly all of the memory cached, VRAM for the
scanout buffers), so 1C is the target form. Its order, from the options' own text (1A is needed
under every ceiling, 1B is a part of 1C): **1A implemented 2026-11-23** ("Step 1" below; the
margin is the flexible budget, 448 MiB: that is the recommendation taken, the author's sentence
names no figure); **1B and 1C as one author-run step, prepared and not executed** ("Step 2"
below: the image's command line and the CMOS carve-out, the values from the measurements
listed there); 1D not now; `vm.max_map_count` left until a title reaches it (2B). The sections
"Options", "Recommendation" and "To decide" stay as proposed.

### Why

Title D's headless run of 2026-11-23 (run `maptable`, commit of the same day, the log local under
`private/games/`) ended in `sceAgcDriverSubmitDcb: buffer #57 ...: the kernel refused the
submission (-12)`, with `amdgpu_vm_validate() failed.` and `Not enough memory for command
submission!` in the kernel log. Every direct allocation of the run was placed in GTT ("0 in
VRAM"), and they add up to more than the GTT holds. Option A's "VRAM when GTT is exhausted"
(`make_backing()`) never ran: it waits for a BO creation to fail, and the kernel does not fail
it.

### Facts

The kernel files are those of the board's kernel, linux v6.18.62 (`uname -r` on the board,
2026-11-23), read line by line for this amendment.

| Fact | Level, source |
|---|---|
| The run: 22,396 direct allocations (6,506 MiB over the run; type 11 6,181 MiB, type 12 325 MiB), **5,272 MiB live at the stop in 16,198 allocations' BOs, none in VRAM**. The first allocation is 3,584 MiB at once (7 BOs of 512 MiB), one is 128 MiB, the rest are blocks of 16 KiB to 48 MiB, 19,515 of them of 16 KiB or 64 KiB. 1,720 MiB of direct memory was mapped at the stop | 1, the run's log recounted (allocations less releases; maps less unmaps, cuts and releases) |
| The BOs' total passed the GTT size (4,824.36 MiB) at log line 34,183 of 87,818; the stop is the last line, 448 MiB later. The log prints only the first three submissions, so it does not say whether buffers #4 to #56 were submitted before or after that line | 1, the same recount; the gap is the log's |
| The board: `ttm.pages_limit` 1,235,035 pages = 4,824.4 MiB; `mem_info_gtt_total` 5,058,703,360 bytes, the same figure; Ariel read 4,815 MiB usable (the total less the pinned part); `mem_info_vram_total` 6,144 MiB, 241 MiB used with the launcher idle (Ariel read 6,109 MiB usable); `MemTotal` 9,667 MiB, `MemAvailable` 9,276 MiB idle and 8,855 MiB at the run's start; no swap; `dma32_pages_limit` 524,288; the kernel command line sets no `ttm.` argument | 1, read on the board 2026-11-23 (`/sys/module/ttm/parameters`, amdgpu's `mem_info_*`, `/proc/meminfo`, `/proc/cmdline`, `/proc/swaps`); the run's `[memory]` line |
| TTM's page limit defaults to half of the system RAM | `drivers/gpu/drm/ttm/ttm_device.c:87-99`, `ttm_tt.c:471-482` |
| amdgpu's GTT size is that limit (`gtt_size = ttm_tt_pages_limit() << PAGE_SHIFT`), read once when the driver starts; on an APU it is capped to the physical RAM, and both Cyan Skillfish PCI ids are flagged `AMD_IS_APU` | `amdgpu_ttm.c:2065-2101`; `amdgpu_drv.c:2196-2197` |
| The limit that refuses is the GTT manager's size: a new GTT resource is `-ENOSPC` once the manager's usage is above it; the usage is the sum of the resources' sizes, counted when each is made | `amdgpu_gtt_mgr.c:113-158` (the check at 128-131), `ttm_resource.c:355-362` |
| A GTT BO gets all its pages when it is created, not at the first touch (the TT is created and populated when the BO's first resource is not the system domain). So the 3,584 MiB allocation holds 3,584 MiB of RAM and of GTT whatever the title maps of it | `ttm_bo.c:136-148` |
| TTM's page limit itself does not refuse: over it, `ttm_tt_populate` asks for a global swap-out and goes on when nothing can be swapped | `ttm_tt.c:379-395` |
| **Why creation succeeds over the ceiling.** Ariel's direct BOs are `VM_ALWAYS_VALID`: they share the reservation object of the VM's root page directory, which the create ioctl holds. `amdgpu_bo_create` validates with `allow_res_evict` set, so when the GTT manager answers `-ENOSPC`, TTM evicts other BOs of the same VM. A GTT BO is evicted to the system domain: it keeps its pages and its CPU mapping and loses its GTT resource | `amdgpu_gem.c:461-473`; `amdgpu_object.c:640-647`, `714-716`; `ttm_bo.c:738-751`, `514-533`, `358-396`; `ttm_bo_util.c:803-821`; `amdgpu_ttm.c:159-163` |
| The evicted always-valid BO goes on the VM's `evicted` list | `amdgpu_object.c:1259-1270`; `amdgpu_vm.c:2280-2289`, `149-160` |
| **Why the submission fails.** Every submission validates the VM's `evicted` list first. That validation runs without `allow_res_evict`, and every candidate for eviction shares the reservation the submission already holds, so nothing can be evicted to make room; the GTT manager's `-ENOSPC` becomes `-ENOMEM` in `ttm_bo_validate`, and the two kernel lines are printed | `amdgpu_cs.c:993-997`, `833-841`, `1475-1478`; `amdgpu_vm.c:588-652` (the loop at 608-627); `ttm_bo_util.c:803-821`, `890-894`; `ttm_bo.c:855-880` |
| What that means for Ariel: once the GTT BOs of one VM add up to more than the GTT size, every later submission of that VM is refused, whatever it draws; the CPU side keeps working. The BO that was evicted is not chosen by Ariel | follows from the rows above; **read in the source and consistent with the run (over by 448 MiB, -12, the two kernel lines), not yet observed as such on the board**: the first board test below does that |
| The kernel reports the GTT manager's usage to user space: `AMDGPU_INFO_MEMORY`, `gtt.heap_usage` (the query `kernel_memory.c` already makes for the sizes) | `amdgpu_kms.c:830-834` |
| A userptr BO (a flexible mapping with GPU bits) is a GTT BO too: it counts in the same manager | `amdgpu_gem.c:542-549`, `570` |
| The console's model: one pool of direct memory, which the CPU reads through its caches; AnyPS5 backs the whole pool with one memory file of 13,824 MiB and creates no object per allocation | level 3: this proposal's Facts above; AnyPS5 6c1efc7 `DirectMemory.cpp:331-342`, `DirectMemory.hpp:10` |
| On this board cached memory is GTT; the CPU reads VRAM at 107 MB/s against 13,607 MB/s (128 times slower), writes at the same speed, and the CP's DMA copies at 31.5 to 31.8 GB/s between either kind. A shader's texture and render-target paths over GTT are still not measured | 1, this proposal's Facts and status line (`20261108-165953-system`, `20261108-170919-system`) |
| The title is told 9,453 MiB of direct memory (VRAM usable + GTT usable, less the flexible budget of 448 MiB and Ariel's reserve of 1,024 MiB). With the 6 GiB carve-out the GTT can hold at most about half of that, whatever the placement rule | `system/libs/kernel_memory.c:38-42`, the run's `[memory]` line |
| The plan already recorded for the image: a small carve-out (scanout buffers only), `ttm.pages_limit` raised to the RAM less the image's measured footprint, the target the console's 13,824 MiB | `docs/ROADMAP.md`, Phase 6, steps 2 to 5; `docs/MINI-SYSTEM.md`, "The direct memory limit"; `docs/BOARD-FACTS/community-and-milestones.md`, "The memory split" |

So the earlier inference held, with one correction: the BO creation does not merely succeed, it
succeeds by putting another of the title's BOs out of GTT, and that BO is what the next
submission cannot bring back.

### Options

Item 1, where direct memory goes when GTT is full. The final form is 1C with 1A under it: 1A is
needed whatever the ceiling is, because the kernel never refuses a creation.

- **1A: Ariel counts the GTT itself.** `make_backing()` asks before each piece: the kernel's GTT
  usage now (`gtt.heap_usage`, which also sees the module images, the SDK's heaps and userptr
  BOs) plus the piece, against the usable GTT less a margin; over it, the piece is made in VRAM;
  with VRAM full too the allocation answers ENOMEM, as today. Size: `kernel_direct.c` only,
  about 40 lines and the tests; no API. Cost to the title on this board: what it allocates after
  the first 4.7 GiB or so lies in VRAM, which its CPU reads 128 times slower. For title D that
  is its allocator's later small blocks (types 11 and 12, the kind that held title A's thread
  stacks); the 3,584 MiB taken at the start stays in GTT although less than half of it is
  mapped. Nothing tells which data deserve the cached memory (the sources give `memory_type` no
  meaning), so the order of allocation decides. Risk: a slow title where today there is a
  refused submission; the margin is a figure to derive (the flexible budget, 448 MiB, is the
  largest GTT user that can still come after an allocation). Tests: off the board, `test_kmem`
  with the fake GPU given a small GTT figure: pieces past it report VRAM, a release gives the
  bytes back (a backing shared by cut blocks only when its last block goes), a display block
  moved to VRAM leaves the count; control: the account switched off puts every piece in GTT and
  those checks fail. On the board (no screen, no sudo): `test_direct` allocates direct memory to
  256 MiB past the usable GTT and submits one empty buffer; with the account off the submission
  must answer -12 with the two kernel lines (this is also the first observation of the facts
  above), with it on the last pieces report VRAM and the submission passes.
- **1B: raise `ttm.pages_limit` on the image's kernel command line** (`CONFIG_CMDLINE` in
  `os/kernel/arielos.fragment`; the GTT size is read once at driver start, so writing the
  parameter later does not move it). At the 6 GiB carve-out the RAM is 9,667 MiB; with
  `2097152` pages (8 GiB, the figure `docs/ROADMAP.md` gives as an example) title D's 5,272 MiB
  would all be cached, and the title would be told about 12,820 MiB (6,109 + 8,183 - 448 -
  1,024). Size: one line in `os/`, an image build, `ariel-update`, a reboot. Cost to the title:
  none; everything is cached. Risk: GTT pages cannot be swapped (no swap) and are all taken at
  creation, so a title that fills 8 GiB leaves about 1.4 GiB for the kernel, the launcher,
  flexible memory and Ariel's own; the bound by `MemAvailable` in `kernel_memory.c` is taken at
  the start only. The value is to be measured (the image's footprint with a title holding its
  memory), not guessed. Without 1A the same refusal returns at the new ceiling. Test: the board
  check above at the new figure; `mem_info_gtt_total` and Ariel's `[memory]` line after the
  reboot; title D's run to its next stop.
- **1C: the small carve-out with the raised limit** (Phase 6, steps 3 to 5; the form closest to
  the console: nearly all of the 16 GiB is cached memory, as the console's unified memory is,
  and VRAM holds the scanout buffers only). `bc250memcfg UMA_SIZE` to 512 or 1,024 MB (2,048 is
  reported not to boot), then 1B's line sized for about 15 GiB of RAM. Size: no code beyond 1A
  and 1B; a CMOS setting only the author makes, which the other system on the board sees too.
  Cost to the title: none on the CPU; the GPU reads everything but the display buffers through
  GTT, a path measured only for the CP's DMA. Risk: whether the launcher (241 MiB of VRAM in
  use today), the title's display buffers moved at registration and the kernel's own VRAM use
  fit the small carve-out is not measured; a framebuffer that does not fit fails to pin (-12,
  `docs/BOARD-FACTS.md`). Test: Phase 6 step 2's measurements first, then the boot check of
  `mem_info_vram_total`, the launcher on the screen and a title A session by the author.
- **1D: back direct memory by fixed chunks of the offset space.** One BO per 512 MiB of direct
  offsets, made when the first allocation reaches the chunk, the low chunks in GTT up to the
  account and the upper ones in VRAM; neighbouring allocations share a BO (16,198 BOs become
  about 11 for this run), a map across two allocations becomes possible (refused today,
  `map_direct()`), and the shape is the references' single range. Size: the largest:
  `make_backing()`, the release path (memory returns to the host only when a whole chunk is
  empty) and `ariel_direct_to_vram()`, which today moves a display buffer's own BO and would
  have to carve the buffer's pages out of a shared chunk. Cost to the title: as 1A (the upper
  offsets are VRAM), decided by offset instead of by order. It does not move the ceiling and
  still needs 1A's count. Tests: all of `test_kmem` and `test_direct` again, the display move
  on the screen by the author.
- **Not offered: tell the title only what GTT holds** (about 4.3 GiB today). Everything would be
  cached, but title D already holds more than that.

Item 2, a later wall, separate from the ceiling: the host allows a process 65,530 mappings
(`vm.max_map_count`, read on the board; the kernel's default, `include/linux/mm.h:203-204`,
`mm/util.c:755`), and each direct mapping record is one host mapping (a BO's mappings are `VM_PFNMAP | VM_IO`,
which the host does not merge: `ttm_bo_vm.c:510`, `mm/vma.c:844`, `1059`).
Title D held more than 16,384 records with 1,788 MiB mapped (commit of 2026-11-23); Ariel's tables
now hold 65,536, so the host refuses first, by name with its errno.

- **2A: the image raises `vm.max_map_count`** at boot (an `os/` setting; `os/` has none today).
  The value is to decide; 262,144 is four times Ariel's table and is my figure, with no source.
  Ariel's tables then need the same answer (grow with it, or stay at 65,536 and stop by name).
  Test: the value read back in the image's boot check; `test_kmem`'s table case at the new size.
- **2B: leave it** until a title reaches it; the stop is by name.

### Recommendation

In steps, each one testable alone:

1. **1A now**: it is the correction of a defect of option A as implemented (a fallback that
   cannot trigger), it is needed under every ceiling, and its board test is also the missing
   observation. Title D then runs on, with its late blocks in VRAM.
2. **1B on the image**, the value from a measurement on the board, so title D's memory is cached
   again at the present carve-out.
3. **1C** when the author is at the board for the CMOS change, after Phase 6 step 2's
   measurements: the final form.
4. **1D not now**: it does not move the ceiling; reopen it if the BO count or a map across
   allocations stops a title.
5. **2B** for the mapping limit until a run shows the need, then 2A.

### To decide

Answered 2026-11-23 (the amendment's status line): 1 yes; 2 the flexible budget, the
recommendation taken; 3 and 4 as one author-run step, the values from the measurements of
"Step 2" below; 5 not now; 6 left (2B).

1. **1A (Ariel counts the GTT and places a piece in VRAM past it)**, as the first step?
2. With 1A: the margin kept free in GTT: **the flexible budget (448 MiB)**, or another figure?
3. **1B (`ttm.pages_limit` on the image's command line)** as the next step? With which value:
   measured first (recommended; I prepare the measurement as a plan), or `2097152` (8 GiB) at
   once?
4. **1C (the small carve-out)**: now, or when Phase 6 step 2's measurements exist
   (recommended)? Which size, 512 or 1,024 MB?
5. **1D (fixed chunks)**: not now (recommended), or as the form of 1A from the start?
6. **`vm.max_map_count`**: leave it until a title reaches it (2B, recommended), or raise it on
   the image now (2A), and to which value?

### Step 1: 1A, implemented 2026-11-23

`system/libs/kernel_direct.c`, `place_of()` under `make_backing()`: before each BO the kernel's
figures are read (`AMDGPU_INFO_MEMORY`, `amdgpu_kms.c:803-834`) and the BO goes

- to GTT while `gtt.heap_usage` + the BO <= `gtt.usable_heap_size` - the flexible budget;
- else to VRAM while `vram.heap_usage` + the BO <= `vram.usable_heap_size` (and the same for
  `cpu_accessible_vram`, the BO being `CPU_ACCESS_REQUIRED`);
- else the allocation answers ENOMEM, with a line naming both heaps, and no BO is made.

What the implementation settled beyond the option's text:

- **For each BO, not for the allocation.** An allocation of several 512 MiB BOs that crosses
  the edge has its first BOs in GTT and the rest in VRAM; a later small BO that still fits is
  GTT again. The per-allocation line ("N BO(s), M in VRAM") stays true; each change of side
  adds one `direct placement:` line with the heaps' figures and the direct bytes in each.
- **Nothing is kept by Ariel.** The usage is the device's, read at the call: the launcher's
  BOs, the module images, the SDK's heaps and userptr BOs are in it, and memory released by
  anyone is room at the next BO. A partial release returns nothing until the backing's last
  block goes (the BO lives until then), which the figure shows by itself.
- **VRAM is counted too, a fact found while implementing.** A VRAM BO made with VRAM full is
  not refused either: the create ioctl tries again without `CPU_ACCESS_REQUIRED`, then with GTT
  allowed (`amdgpu_gem.c:474-483`; `amdgpu_object.c:682-686` lets a user's VRAM BO live in
  GTT), which is the same overflow by another door. Read in the source, not observed on the
  board. `ariel_direct_to_vram()` asks the same question before moving a display piece ("no
  VRAM for its piece; it stays in GTT" when there is none).
- **The query failing** makes no BO on a guess: a named line and ENOMEM.
- **The size the title is told is unchanged** (`kernel_memory.c`: VRAM usable + GTT usable -
  448 - 1,024). With 1A what can be backed is (GTT usable - 448 - the other GTT users) + (VRAM
  usable - the other VRAM users); the two agree while the other users of both heaps stay within
  Ariel's reserve of 1,024 MiB. On the run below they held 238 MiB of GTT at the edge; the
  launcher holds 241 MiB of VRAM idle.

Tests: `test_kmem` case 8, 55 checks (208 in all), the fake GPU counting each heap as the kernel
does and, as the kernel, refusing no creation: below the edge GTT; across it VRAM from that BO
on (three BOs: one GTT, two VRAM); a small BO that fits is GTT; both heaps full ENOMEM and no
BO; GTT released by the title or by another user is GTT again; a partial release is not room;
a display piece moves only with room in VRAM; the query failing. Judged by the fake's count of
creations over a heap (0). Control: the fake reports no usage and the same allocation makes two
creations over the GTT, counted. Against the 2026-11-23 commit 30 of the 55 fail. `make -C system check`
exits 0.

On the board (title D, headless, 240 s, no `--allow-tess`, run `gtt1a`, the log local under
`private/games/`): **no refused submission, the kernel log empty.** The run went past the old
stop (2,821 calls against 2,494; 120,513 log lines against 87,818) to a stop of Ariel's own in
libSceAudioOut2 (`sceAudioOut2ContextAdvance`: 16 grains advanced and not pushed, thread
"AK::AudioMgr"), which is the next item. The log prints only a queue's first three submissions,
so "no refusal" is the absence of the refusal's line and of the two kernel lines, not a count
of submissions accepted. The placement: the first VRAM BO at log line 6,704, a 40.5 MiB
allocation, with the GTT at 4,359 of 4,815 MiB usable (4,121 MiB of direct BOs and 238 MiB of
other users). At the stop: **4,129 MiB of direct BOs in GTT, 1,961 MiB in VRAM** (6,090 MiB,
17,635 allocations' BOs); 25,756 of the run's 26,235 allocations have their BO in VRAM (3,890
MiB over the run: type 11 3,696 MiB, type 12 194 MiB), 12,339 of them of 64 KiB. So the cost
the option named is the whole of it: the 3,584 MiB taken at the start fills the GTT, and
nearly every block the title's allocator hands out afterwards is memory its CPU reads at 107
MB/s. Step 2 removes that.

Not done: the board case of `test_direct` the option describes (direct memory to 256 MiB past
the usable GTT, one empty submission, with the account off as the control). The account has no
switch in the code, and none was added for a test; the observation on the board is the pair of
title D runs (2026-11-23 `maptable`: -12 with the two kernel lines; `gtt1a`: none).

### Step 2: the raised limit and the small carve-out, author-run

Prepared 2026-11-23, **not executed; no file under `os/` is changed yet.** 1B and 1C together:
the image's kernel command line raises the GTT ceiling, and the CMOS carve-out shrinks to what
scanout needs. With both, a title's direct memory is cached memory again and 1A stays under it
as the edge's rule.

**What changes.**

| What | Where | Today | After |
|---|---|---|---|
| The GTT ceiling | `os/kernel/arielos.fragment`, `CONFIG_CMDLINE` (line 32): the argument `ttm.pages_limit=<4 KiB pages>` added. TTM is built into the image's kernel (`CONFIG_DRM_AMDGPU=y`, line 45), so the parameter is read from the command line (`ttm_tt.c:471-482`), before amdgpu reads the GTT size once (`amdgpu_ttm.c:2065-2101`) | no `ttm.` argument: 1,235,035 pages, 4,824.4 MiB (half of the RAM) | a value from the measurements below |
| The carve-out | extended CMOS, by `bc250memcfg UMA_SIZE <MB>` run with sudo on the board's other system, then a reboot (`docs/BOARD-FACTS/community-and-milestones.md`, "The memory split"). Not a file of the image; the other system on the board sees the same value | 6,144 MB | 512 or 1,024 MB (2,048 is reported not to boot; never tried here) |
| The image's boot check | `os/image/first-boot-check.py`, judgement 7 (`BOARD_VRAM`, 6,144 MiB expected) and its text in `os/README/board.md` | 6,144 | the new carve-out |
| `docs/BOARD-FACTS.md`, `docs/ROADMAP.md` Phase 6 (steps 2 to 5), `docs/MINI-SYSTEM.md`, the direct-size row of `docs/PS5-ALIGNMENT.md` | | | the figures read after each change |

Nothing in `system/` changes: `kernel_memory.c` reads the two heaps and `MemAvailable` at
start, and `make_backing()` asks the kernel before each BO.

**The values, derived (candidates; the measurements decide).** The board's RAM today: `MemTotal`
9,667 MiB beside the 6,144 MiB carve-out, 15,811 MiB in all; `MemAvailable` 9,276 MiB with the
launcher idle, so 391 MiB are in use then; 8,855 MiB at title D's start (2026-11-23, the Facts
above). GTT pages are taken when a BO is made and cannot be swapped (no swap), so what the
limit leaves is all the kernel, the launcher, the services, flexible memory without GPU bits
and Ariel's own allocations have.

| Carve-out | `MemTotal` expected (15,811 less the carve-out; to read) | Candidate `ttm.pages_limit` | RAM left outside GTT when a title fills it | The title would be told (VRAM usable + GTT usable - 448 - 1,024) |
|---|---|---|---|---|
| 6,144 MB (today; 1B alone) | 9,667 MiB (read) | `2097152` (8,192 MiB, the example of `docs/ROADMAP.md`) | 1,475 MiB | about 12,820 MiB (6,109 + 8,183 - 1,472) |
| 1,024 MB | 14,787 MiB | `3407872` (13,312 MiB: the same 1,475 MiB left) | 1,475 MiB | about 12,820 MiB |
| 512 MB | 15,299 MiB | `3538944` (13,824 MiB: the same 1,475 MiB left) | 1,475 MiB | about 12,820 MiB |
| 512 MB, the console's figure | 15,299 MiB | `3793664` (14,819 MiB = 13,824 + 448 + 1,024 less 477 MiB of VRAM usable, taking the 35 MiB the kernel keeps of the carve-out today) | 480 MiB | 13,824 MiB |

The last row is the target of `docs/ROADMAP.md` step 5. It leaves 480 MiB where 391 MiB are in
use with the launcher idle and nothing running: it is offered only if measurement M1 shows the
system under a title fits it with room to spare, which today's figures do not suggest. The
"1,475 MiB left" rows keep what the 8 GiB example leaves; M1 says whether that is generous or
short. The title is never told more than `MemAvailable` at its start allows
(`kernel_memory.c`), whatever the limit.

**Measurements before choosing** (no reboot, no sudo, no screen question; each read on the
image over SSH):

- **M1, the RAM outside GTT under a title.** `/proc/meminfo` (`MemTotal`, `MemAvailable`,
  `Shmem`, `Slab`), amdgpu's `mem_info_gtt_used` and `mem_info_vram_used`, three times: the
  launcher idle; title D at its stop; title A in its menu (the author's session). The figure is
  `MemTotal - MemAvailable - mem_info_gtt_used` (what is in use and is not GTT). The limit is
  then `MemTotal` less that figure's peak, less the flexible budget (448 MiB), less a floor
  kept free. The floor is a figure to decide with the peak in hand; I have no source for one.
- **M2, what VRAM must hold with a small carve-out.** `mem_info_vram_used` at the same three
  moments (241 MiB with the launcher idle today), and per process the `drm-memory-vram` lines
  of `/proc/<pid>/fdinfo/<the DRM fd>` for the launcher and `ariel-run`: the launcher's display
  buffers and heaps, the SDK heaps `ariel-run` makes in VRAM, the title's display pieces moved
  at registration, the kernel's own part. The carve-out is the smallest of 512 and 1,024 MB
  whose usable size (the total less what the kernel keeps: 35 MiB today) holds that peak. If
  the peak is above about 990 MiB, 1C waits: what Ariel itself puts in VRAM is looked at
  first.
- **Not measured by these, and still open:** what a shader's texture and render-target reads
  cost through GTT (only the CP's DMA is measured); T5 below is the first look at it.

**M1 and M2, measured 2026-11-24** (two of the three moments; `private/work/titleD/board/m12.sh`,
run `m12a`: the launcher idle, then title D headless at 230 s of 240, dmesg of the run empty).
Why now: title D's load is bound by CPU reads of its direct memory placed in VRAM
(`research/title-d-load-profile.md`).

| Moment | `MemTotal` | `MemAvailable` | `gtt_used` | M1: in use, not GTT | `vram_used` | Per client (fdinfo) |
|---|---|---|---|---|---|---|
| Launcher idle | 9,667 MiB | 9,096 | 27 | **544 MiB** | 230 MiB | launcher: VRAM 214 MiB, GTT 20 MiB |
| Title D, 230 s | 9,667 | 4,364 | 4,368 | **936 MiB** | 4,097 MiB | launcher as idle; `ariel-run`: VRAM 3,869 MiB, GTT 4,343 MiB |

- Title D's direct memory at the run's last placement line: 4,129 MiB in GTT and **3,902 MiB in
  VRAM**, 8,031 MiB in all (the 2026-11-23 run's 1,961 MiB in VRAM was earlier in the load).
  The `ariel-run` client's VRAM (3,869 MiB) is that direct memory within the two counts'
  difference: Ariel's own VRAM (SDK heaps, display) is small, not separable here.
- **M2 so far:** what must stay in VRAM is the launcher's 214 MiB plus Ariel's small part. The
  third moment, title A in its menu on the screen with its display pieces moved to VRAM, is the
  author's session and still decides the peak.
- **M1 so far:** 936 MiB in use outside GTT under title D (the 1,475 MiB rows leave room; the
  "console's figure" row's 480 MiB does not).
- **1B alone does not hold title D**: at today's carve-out the 8,192 MiB limit gives about 8,183
  MiB usable, less the 448 MiB flexible budget = 7,735 MiB, under the 8,031 MiB title D used by
  230 s; about 300 MiB would still go to VRAM. Only the small carve-out (1C) puts all of it in
  cached memory.
- After the run `vram_used` read 2,437 MiB for a while and then 230 MiB: VRAM is released some
  seconds after the process ends (GTT at once). A measurement right after a run is read late.

**The tests, one at a time** (the author's runs; each with what to expect and what is a
failure). Order: the limit first at today's carve-out, the CMOS change after it.

| # | Run | Expect | Failure |
|---|---|---|---|
| T1 | The image built with `ttm.pages_limit=<the 6,144 MB row's value>`, sent, `ariel-update`, reboot. Read `/proc/cmdline`, `/sys/module/ttm/parameters/pages_limit`, `mem_info_gtt_total` | The argument on the command line; the parameter equal to it; `mem_info_gtt_total` = the value x 4,096 bytes; the launcher on the screen; the boot check's judgements as before | `mem_info_gtt_total` still 5,058,703,360 (the argument is not read: then the parameter's name or TTM's build is wrong, nothing else is tried); no boot (the pendrive is written again, `os/README/boot-system.md` "What it does not cover") |
| T2 | Title D, headless, 240 s, as the run of step 1 | The `[memory]` line: GTT usable near the new figure, the title told about 12,820 MiB; every allocation "0 in VRAM", no `direct placement` line; no `amdgpu_vm_validate` in the kernel log; the same stop as step 1's run or a later one; `MemAvailable` after the run back to the idle figure | A `direct placement: VRAM` line below the title's 5.3 GiB (the count is wrong); an OOM-killer line in the kernel log; the board not answering (then nobody resets it unattended: the author is at the board for this one) |
| T3 | Title A, on the screen, the author's session (menu, one load) | As the approved run of 2026-11-08: about 600 flips per 10 s in the menu, the display pieces "moved to VRAM" | Slower than that run; a display piece "stays in GTT" |
| T4 | The CMOS change: on the other system, `sudo bc250memcfg UMA_SIZE <512 or 1024>`, reboot it once to see that it still starts its own session with that carve-out, then boot the image built for that row (its `ttm.pages_limit`, its boot-check figure). Read `mem_info_vram_total`, `MemTotal`, `mem_info_gtt_total` | `mem_info_vram_total` = the carve-out; `MemTotal` near the table's figure; the launcher on the screen; no `Failed to pin framebuffer` in the kernel log; the boot check passes with the new figure | No boot of either system (the way back below); `Failed to pin framebuffer with error -12` (the carve-out is too small for the launcher: back to 1,024 or to 6,144) |
| T5 | Title A, on the screen, as T3 | The display pieces "moved to VRAM"; the menu's flips as T3 (the GPU now reads everything else through GTT: this is the first measurement of that path) | "no VRAM for its piece; it stays in GTT" followed by a pin failure; flips well below T3's (then the GPU's GTT cost is real and is recorded before going further) |
| T6 | Title D, headless, 240 s | As T2, the `[memory]` line with the small VRAM | As T2 |

**The way back to today's configuration.** The image: keep today's
`os/out/arielos-0.4-dev.efi` and its `.sha256` aside before the first build of this step;
`ariel-update` with that file and a reboot restore the command line with no `ttm.` argument (an
update has no way back by itself, `os/README/boot-system.md`). The carve-out: `sudo bc250memcfg UMA_SIZE
6144` on the other system and a reboot. If neither system boots after the CMOS change, a CMOS
clear erases the value (`docs/BOARD-FACTS/community-and-milestones.md`); the split the author's modified BIOS then
applies is not recorded here (the stock BIOS: 8 GB / 8 GB), so `UMA_SIZE 6144` is set again
after it. In that order when both go back: the image first (a limit sized for 15 GiB of RAM
must not meet 9.6 GiB of it; the title's figure is bounded by `MemAvailable`, the limit itself
is not), then the carve-out.
