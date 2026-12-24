# Batch "libc 1": libSceLibcInternal for a stub libc.prx, the heap and the thin functions (2026-11-09)

Scope: `sdk/PROPOSAL-libc-internal.md` step 2 (option A, approved 2026-11-09). Title H ships a
stub `libc.prx`, so Ariel answers its 158 libSceLibcInternal function imports. This batch: 106
of them, the heap (7), `sceLibcMspace*` (7), and the thin functions (92). Batch "libc 2" takes
stdio, the printf family, time, setjmp / longjmp, exit / atexit, `strerror`, `_init_env`,
`getprogname`, `__isthreaded`. Code: `system/libs/libc_core.c`, rows in `nid_table.c` (the
names hashed, each found among H's unbound imports). Test: `system/test_libc_core.c`.

The rows are bound only for a stub `libc.prx`: for titles A to C the second instance of their
own `libc.prx` is searched first and answers every one of these NIDs (the loader looks in the
title's modules before Ariel), so their binding does not change (board run below).

## The allocator (Ariel's own code)

| Point | Choice, source |
|---|---|
| Layout | A 32-byte header in the region before each payload (size with in-use / fence bits, the previous chunk's size, the owner, a check word = address ^ a constant); payloads aligned to 32. AnyPS5 6c1efc7 `core/libs/prx/libc/src/Mspace.cpp:21-23` uses the same minimum alignment (level 3); the PS5's own allocator layout is not known |
| Free chunks | 64 lists by the size's highest bit, first fit, neighbours merged on free; each region ends in a used fence chunk |
| Bad pointer | `free`, `realloc`, `malloc_usable_size`, `sceLibcMspaceFree` / `Realloc` / `MallocUsableSize` of a pointer that is not a live block of that pool stop the run naming the call (a double free included). The PS5's behaviour is not measured |
| Locking | One mutex per pool; the mspace flag 1 (thread-unsafe) is accepted and still locks |

## The heap (malloc and the rest)

On the title's flexible memory, the PS5's model (proposal, "To decide" 2): the heap grows by
`sceKernelMapNamedFlexibleMemory(len, prot 0x3, name "ariel libc heap")`, at least 16 MiB a time
(Ariel's figure: the PS5's libc sizes its heap from `sceLibcParam`, which a stub title lacks), so
the title's flexible budget sees it. A failed map: NULL and ENOMEM.

| Function | Behaviour |
|---|---|
| `malloc(n)` | `n` 0 a unique block; ENOMEM on failure |
| `free(p)` | NULL nothing |
| `calloc(n, s)` | an overflowing product ENOMEM and NULL; the block zeroed |
| `realloc(p, n)` | NULL `p` = malloc; `n` 0 frees and returns NULL (AnyPS5 `Mspace.cpp:208`, the same rule as its mspaces); shrinks in place; grows in place into a free neighbour, else moves |
| `posix_memalign(out, a, n)` | EINVAL (returned, errno untouched) for `a` under 8 or not a power of two, ENOMEM returned (POSIX; AnyPS5 `FileAndHeap.cpp:1030`) |
| `aligned_alloc(a, n)` | `a` not a power of two: EINVAL and NULL |
| `malloc_usable_size(p)` | the payload's bytes (a multiple of 32), 0 for NULL |

Ariel's own allocations the title frees (`realpath` with a null buffer) come from this heap too:
the loader aims `ariel_app_heap` at it for a stub `libc.prx` (`kernel_sanitizer.c`).

## sceLibcMspace* (7 of H's imports, plus Destroy)

AnyPS5 6c1efc7 `Mspace.cpp:145-299` (level 3, read, not copied): the handle is the region's base;
Create refuses (EINVAL, NULL) a null or not 16-byte-aligned base, under 96 bytes, flags other
than bit 0, or a region overlapping another mspace (one wholly inside another's region is
allowed: AnyPS5 also requires it to lie in a live block, Ariel does not check that); the first
64 bytes are the header; failures of Malloc / Calloc / Realloc ENOMEM, an unknown handle EINVAL;
PosixMemalign returns EINVAL / ENOMEM; MallocUsableSize takes the pointer only. At most 64 live
mspaces (Ariel's figure). `sceLibcMspaceDestroy` (0, or -1 for an unknown handle) is not
imported by H and comes with Create.

## The thin functions

Bound to glibc's own (70): the ABI and the behaviour are the same on FreeBSD amd64 and Linux
x86-64 (`long` 64-bit, `long double` x87 80-bit, `wchar_t` 4 bytes): ctype (`isalnum`,
`isspace`, `isupper`, `isxdigit`, `tolower`, `toupper`), `mem*` / `str*` without allocation or
errno (20), `strtok` / `strtok_r`, `atof` / `atoi` / `atol`, `wcslen` / `wmemchr` / `wmemcmp`,
the math functions (34), `qsort`, `bsearch`. FreeBSD's msun does not set errno
(`math_errhandling` = `MATH_ERREXCEPT`); glibc's does, but in the host's errno, not the title's,
so the title sees FreeBSD's behaviour. Not judged: the last-bit results of Sony's math library
against glibc's, and the order of equal elements after `qsort` (glibc's is a merge sort).
Since lot hb6 (`libc-hb6.md`, 2026-11-19) the six ctype rows are Ariel's own class table, not
glibc's: the console answers with Dinkumware's mask bits (glibc's `isalpha('a')` is 0x400, the
console's 0x10).

With code of their own (22, besides the heap and the mspaces): `strtol` ... `strtold` and
`wcstol` ... `wcstold` (14: glibc's call, its errno copied to the title's, ERANGE 34 and EINVAL 22 being the same
numbers on FreeBSD, the host's errno put back); `strdup` / `strndup` (the copy in the title's
heap); `__isfinite`, `__isfinitef`, `__isinff`, `__isnormal`, `__isnormalf` (1 or 0; glibc's
`__isinff` gives -1 for -inf; AnyPS5 `Math.cpp:942-944, 3724`); `rand` (AnyPS5 `Math.cpp:
3965-3982`, level 3: a 64-bit LCG, state 1, multiplier 0x5851f42d4c957f2d, increment 1, bits
32..61; glibc's differs and its RAND_MAX is 0x7fffffff). `srand` (added 2026-11-18 for Hc; AnyPS5
5e58891 `Math.cpp:5019-5022`, level 3): the seed is stored as the whole 64-bit state,
zero-extended, under rand's lock, so `srand(1)` restarts the start sequence and `srand(0)`'s first
value is 0; glibc's `srand(1)` + `rand` gives another first value (the test's control).

## Checks

`test_libc_core`: 96 checks. The heap (malloc(0), alignment, usable sizes, realloc in place and
moved, calloc zeroing a reused block and its overflow, posix_memalign at every alignment from 8
to 1 MiB and its refusals, aligned_alloc, growth by a region that holds a 40 MiB block, a refused
map, 200,000 random operations with every block's bytes checked, nothing in use after, a double
free and a wild free stopping the run); the mspaces (Create's refusals, the handle, a nested
mspace, unknown handles, the header, a full-region block, Calloc / Realloc / PosixMemalign,
100,000 random operations, a merge check, a free of another mspace's block stopping the run);
the thin functions (errno copied and the host's put back, strdup in the title's heap, the
classification values, rand's first value and range). Controls, both seen: an allocator that does
not merge freed neighbours fails the merge check; glibc's `strtol` called bare leaves the title's
errno at 0.

Board `20261109-190737-system`: run-a, run-b 45 s exit 0 (unchanged), run-c unchanged
(`sceRtcGetCurrentClockLocalTime`), run-h: `[check] libc.prx: 1872 of 1874 ... a stub
library`, eboot.bin 298 import slots from Ariel, 51 functions + 1 data object of
libSceLibcInternal left to batch "libc 2"; it stops at its entry's first call, `_init_env`
(`bzQExy189ZI`, `eboot.bin+0x139`).
