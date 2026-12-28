# The libc parameters and the heap of the second `libc.prx` (2026-12-24)

Ariel loads the title's `libc.prx` twice, the second instance standing in for the system's
`libSceLibcInternal` (`docs/DECISIONS.md` 2026-11-07). This file records what a `libc.prx` reads to make
its heap, and what the second instance is given. Code: `system/libs/kernel_rtld.c`
(`ariel_libc_internal_proc_param`), `system/loader/module.c` (`module_load_internal`); test:
`system/test_libc_heap.c` (21 checks, two mutants).

## The defect (level 1, title I's sixth board run, 2026-12-24)

Each instance's `DT_INIT` ran the title's malloc initialiser. Title I's allocated 1366 MiB of direct
memory at offset 0, then again at 0x55600000, the second mapped with the fixed flag over the first at
0x300000000. The first block stayed allocated and its contents were lost; the title's 6544 MiB texture
allocation then failed by 180 MiB.

## The fields (level 1: disassembly of six `libc.prx` files, titles A, B, C, E, G, I)

`_malloc_init` calls `sceKernelGetProcParam` and reads the libc parameters at +0x38 of the process
parameters (record size at least 0x40). A null pointer on the way, or a libc record under 0x40 bytes, makes
it return 1. Field names are descriptions of what the code does with them, not the console's names.

| Offset | Read when | Use |
|---|---|---|
| +0x00 u64 | always | the record's size |
| +0x08 u32 | always | its version |
| +0x0c u32 | version >= 2 | 1: the title gives heap settings; otherwise +0x10..+0x38 are ignored, the heap has no limit and grows on demand |
| +0x10 | +0x0c is 1 | pointer to the heap size (u64, rounded up to 64 KiB; from 0xffffffffffff0001 up: no limit); null: 0x40000 |
| +0x18 | the same | pointer to a u32: nonzero, nothing is mapped at start-up |
| +0x20 | the same | pointer to a u32: nonzero, the heap grows on demand up to the size; else it is one block of that size |
| +0x28 | the same | pointer to a u64: the first block of a growing heap |
| +0x30 | the same | the malloc replacement table: size (at least 0x70), version, then initialise, finalise, malloc, free ... |
| +0x38 | the same | the operator new / delete replacement table |
| +0x40 | version >= 3 | an allocation granularity |
| +0x50 | version >= 5 | nonzero: the mapped heap is locked |
| +0x60 | size >= 0x68 | the replacement table for TLS: its initialiser is called, its functions go into the table handed to libkernel |
| +0x70 | version >= 9 | debug flags |
| +0x78 | size >= 0x80 | the stack size of the libc's own threads |
| +0x90, +0x98 | size >= 0xa0 | not established |
| +0xa0 | size >= 0xa8 (not in I's) | not established |

With a replacement table, the libc calls the table's initialiser and makes no heap. Its first entries must
all be set, or it raises 0xa0020010. With an empty one it asks
`sceKernelGetSanitizerMallocReplaceExternal`, then makes its own heap, named `SceLibcHeap`, from
**flexible** memory (`sceKernelMapNamedFlexibleMemory`, the `Internal` form in A, C, E and G), in
64 KiB steps when it grows on demand. The libc itself never asks for direct memory: title I's 1366 MiB and
title A's 256 MiB `dlmalloc_extra` come from the titles' own initialisers.

## What the titles declare

| Title | Heap size | On demand | malloc replacement | TLS replacement | Second instance |
|---|---|---|---|---|---|
| A | no limit | yes | yes | no | yes |
| B | no limit | yes, first block 20 MiB | no | no | no |
| C | 0 | no | yes | yes | yes |
| D | none | no | yes | no | yes (its coverage list of 2026-11-22; its modules are not here to read) |
| E | 512 MiB | yes | yes | yes | yes |
| F | 1 MiB | no | no | yes | no |
| G | no limit | yes | yes | no | no |
| I | 0 | yes | yes | no | yes |

Title H's `libc.prx` is a stub: no second instance.

## What the second instance is given

The title's process parameters (size, magic, SDK versions and every other field) with the libc pointer
aimed at a record of Ariel's: size 0x40, version 2, +0x0c 1, heap size no limit, on demand, the other
pointers null. The later fields are absent by the libc's own size and version checks.

Removing only the replacements is not enough: title I declares a heap size of 0 beside its replacement, so
the libc's own `malloc` would answer null (mutant 2).

Only that instance's import changes; the title's libc and every other caller get the title's record.

## The console

- The library is a system module, separate from the title's libc (level 2: the modules import the two
  under different names). Title H's stub `libc.prx` imports `malloc`, `free` and `posix_memalign` from
  `libSceLibcInternalExt` (level 1, `libc-ext.md`), so the system side has an allocator of its own to offer.
- **Inference, no source:** that this allocator ignores the title's replacements, how large its heap is and
  which budget it is charged to. The heap here uses the title's flexible budget (448 MiB), as Ariel's own
  libSceLibcInternal does for title H.

## Pointers between the two instances

Read in the nine modules of titles A, C, E and I that import `libSceLibcInternal` (title D's are not here):

- None imports `strdup`, `getline`, `setlocale` or the exception allocation.
- `libScePfs` (`memalign` / `free`) and `libSceJobManager` (`operator new[]` / `delete[]`) free only their
  own blocks. `libSceFontGsm` allocates nothing. `libSceNpCppWebApi` uses `sceLibcMspace*` on memory the
  caller gives it.
- `libSceNpCppWebApi` has `operator delete` without `operator new`: 69 calls in title I's, 141 in A's, 143 in
  C's, 139 in E's (two more modules: 3 and 2). Each is in a function reached only through a data pointer,
  as a class's deleting destructor is; the titles import none of those destructors.

So no crossing is seen. Not decidable by reading: a title that deletes such an object of its own heap through
the virtual destructor. It would now meet the libc's heap error (`sceLibcInternalHeapErrorReportForGame`, then a
trap), where before both instances shared the title's allocator. The run that would show it: title A, past its
loading and into its network and save features. Run on the board so far: title I
(2026-12-24, 2 s of start-up: one title heap, the second instance's own 64 KiB on flexible memory, no heap error).

**Shared diagnostics** (known limit): both instances get the one mspace id mask and table of
`sceLibcHeapGetTraceInfo` (`system/libs/libc_internal.c`). The second instance's start-up with its own heap zeroes
the mask after the title's initialiser may have made an mspace, so a later mspace can get an id in use and a heap
error report the wrong number. The table is used for checks only with the heap debug flags, 0 in these titles.

## Checks

- `test_libc_heap`: 21 checks on a stand-in module. The control with the title's record given to both
  instances counts the title's initialiser twice; the one that keeps the title's heap settings gets no memory.
- Once, not versioned (the files are private): the same test on the six real `libc.prx` files, with
  stand-in kernel functions. All six pass 21 of 21, map nothing at start-up and 0x10000 at the first
  allocation; with the title's record each runs the initialiser twice.
