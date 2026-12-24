# libSceLibcInternalExt, lot 9: the heap diagnostics and the stub's heap (2026-11-10)

Part III import coverage, class A (`research/import-coverage/functions-class-a.md`): the five rows of
libSceLibcInternalExt left unbound after lot 8. Code: `system/libs/libc_internal.c`, rows in
`system/libs/nid_table.c`; test: `system/test_libc_internal.c` (92 checks, two controls). The NIDs
are the names hashed (`tools/ps5scan/ps5scan.py nid`), each equal to the title's import.

## Who imports them

| Function | NID | Importers |
|---|---|---|
| `sceLibcInternalBacktraceForGame` | `EHsF2i9FXPM` | the `libc.prx` of A, B, C (both instances: libc and libSceLibcInternal) and H's stub `libc.prx` |
| `sceLibcInternalHeapErrorReportForGame` | `al3JzFI9MQ0` | the same |
| `malloc`, `free`, `posix_memalign` | `gQX+4GDQjpM`, `tIhsqj0qsFE`, `cVSk9y8URbc` | H's stub `libc.prx` only |

## What the call sites show (level 1, title A's `libc.prx`; C's has the same count)

- **BacktraceForGame**, four calls (`+0x6691`, `+0x7de6`, `+0xe89e`, `+0xef70`) through the PLT
  stub at `+0x1166f0`. Each follows a `printf`-like call (`+0x101e0`) of
  `"[%s] Please use SCE_LIBC_INIT_MALLOC_MANAGED_SIZE() before ..."` (`+0x1558fb`, `+0x157d8f`)
  whose argument is `lea 0x3b0(%rbx)`: the mspace's name at mspace+0x3b0. The same pointer is
  the only argument; the result is not read and the code goes on.
- **HeapErrorReportForGame**, one call (`+0xf7f4`, PLT stub `+0x116760`) in the function at
  `+0xf7c0` `(mspace, block)`: it runs a check (`+0x9a30`, `rdx = mspace`); 0 returns 0; any other
  value `e` calls the report with `(mspace, block, e)` and then `+0x4910`, which stores
  `0xa002000b` at `%fs:0x28` and executes `int 0x45` (the process's fatal trap) and `ud2`. So the
  report returns and the caller ends the process.

## The console's output (level 4, a third party's measurement)

What the report prints when a payload calls it on a PS5 with firmware 13.60 (AnyPS5 6c1efc7
`docs/dev/debt/libc.md:66-68`, `core/libs/prx/libc/src/HeapDiagnostics.cpp:76-92`):

```
[SceLibc] A heap error is detected.
[SceLibc] -- Mspace Name --
[SceLibc] <the string at mspace+0x3b0>[ (%2u) of the u32 at mspace+0x3f4, when not 0]
[SceLibc] -- Error reason --           (error 1 only)
[SceLibc] segment out of range.        (error 1 only)
[SceLibc] pid:<0x..> tid:<0x..>
```

Only error 1 has a reason: 38 more values were tried and none printed one. What the block holds
makes no difference. A null mspace is a fault. The name offset 0x3b0 is confirmed at level 1 by A's
own code (above); 0x3f4 is AnyPS5's only. What the backtrace prints on the console is not known
(AnyPS5 prints one line).

## What Ariel does

- `sceLibcInternalBacktraceForGame(name)`: one line `[libc] backtrace of heap "<name>" requested
  from <caller>`; no frames (nor in AnyPS5).
- `sceLibcInternalHeapErrorReportForGame(mspace, block, error)`: the console's lines above, the
  name bounded by the 0x44 bytes up to +0x3f4, pid = `getpid` (Ariel's `ariel_getpid`), tid = the
  title's thread id (`scePthreadGetthreadid`), then one `[libc] heap error` line with the block and
  the caller. They go to Ariel's stdout, the descriptor the title's own stdout writes to (on the
  console they go through the title's stdout; the text is the same, the order against the title's
  buffered output may differ). A null mspace: a `[warn]` line and nothing else (the caller traps
  next).
- `malloc`, `free`, `posix_memalign` for the stub: the same functions as libSceLibcInternal's
  (`libc_core.c`, batch libc 1). The stub's code never calls them (every export is
  `xor eax, eax; ret`, `sdk/PROPOSAL-libc-internal.md`); the rows only bind its imports.

## Test

`test_libc_internal` (lot 9 part): error 1 with a name and number 3 prints the six lines (" ( 3)",
the reason); error 2 with number 0 prints neither; an unterminated name stops at +0x3f4; a null
mspace prints only the warning; the backtrace line names the heap. Control 2: "error 2 prints a
reason" must fail, and does.

## Board

Nothing to see in a normal run: both are called only on a heap misuse (the managed size not set,
a corrupt block). If a run prints `[SceLibc] A heap error is detected.`, the title's heap is
broken; the lines before it name the mspace.
