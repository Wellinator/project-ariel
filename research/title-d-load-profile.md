# Title D's load: where the ~150 s to the first flip go (measured)

Measured 2026-11-24 with `ariel-run --profile`: every 5 s the process's CPU
(/proc/self/stat), storage bytes (/proc/self/io `read_bytes`) and read-call bytes (`rchar`), each
busy title thread with one sample of where it is (`trap_sample`, at most 4 running threads per
interval), and Ariel's functions with the most time. Headless run `prof1`, 240 s, ArielOS, page
cache warm (the title had run since the boot; 4.4 GB cached). Log:
`private/games/<title D>-logs/run-20261124-prof1.log`; dmesg of the run empty, no refused line.

## What was measured

| Interval | Cores busy | Storage read | Who runs |
|---|---|---|---|
| 0-40 s | 1.0-1.3 | 0 MB | the main thread alone, 98-99% |
| 40-60 s | 3.6-9.0 | 0 MB | main + the loader thread + workers |
| 60-145 s | 2.1-5.5 | 0 MB | main + the loader thread ("AsycGameDtaLoad"), both 99% |
| 145-160 s | 2.1-3.8 | 0 MB | first flip at 160 s (one), command buffers resume |
| 165-215 s | 8-12 | 0 MB | all 12 workers (`PWorker_0-6`, `LWorker_0-2`), main, loader: 97-100% |
| 220-235 s | 2.4-3.4 | 0 MB | steady flips (12, then 17 per 5 s) |

- **Storage: 0 bytes read** from the device in every interval (`read_bytes`); the reads (`rchar`,
  up to 125 MB per 5 s) all come from the page cache. With a warm cache the load is not I/O.
- **Ariel's own CPU is small.** The function table is waits (`k_WaitSema`, `sceKernelUsleep`,
  `k_WaitEqueue`, `k_WaitEventFlag`: threads asleep, no CPU). The non-wait functions take at most
  ~5 s of thread time per 5 s interval on 12 cores (the rwlocks at 175-215 s: ~4.9 s, 8.5 M
  write locks per 5 s), i.e. under 10% of the busy CPU.
- **The CPU is the title's own code** (`eboot.bin`). The loader thread was sampled in one loop
  in 26 of its 29 samples from 80 s to 225 s: `eboot.bin+0x2bb4220..0x2bb4245`, a loop that walks an
  array of 8-byte pointers from its end down to an index, moves each entry one slot up, and
  calls the old entry's virtual slot 1 when it is not null (an element shift on insert/erase in
  a pointer container; a nearby loop at `+0x2bb4180` moves 128 bytes and clears the source, a
  move on growth). It is reached from several callers (`+0x2bb3f53`, `+0x11efaab`), so it is a
  shared container routine, not one caller's.
- **Cold cache** (run `ca1`, first run after a boot, no --profile): 240 s gave one flip;
  `sceKernelAprWaitCommandBuffer` summed 118 s over 39,049 calls, against 5.7 s over 39,532 warm
  (`ca2`). A cold load adds the storage time on top of the warm CPU time.

## What this does and does not say

- Says: with a warm cache, the ~150-220 s are CPU work in the title's own code, on 1-2 cores
  for most of the time, 12 cores at the end; not storage, not Ariel's functions.
- Does not say: whether the title does the same amount of work on a PS5. The PS5's CPU is the
  same Zen 2 family (public specifications: 8 cores at up to 3.5 GHz on the console, 6 cores / 12 threads on the BC-250, the 12 seen busy in this run), so a
  CPU-bound load of this length on the board would be a similarly long load on the console,
  unless the title does more work here. A container shift loop dominating a thread points at a
  container far larger than expected or rebuilt over and over; whether an answer of Ariel's
  drives that (a count, a size, a query) is not known.
- Sampling: one sample per thread per 5 s (at most 4 threads); 39 samples for the loader
  thread. The table above is from the CPU counters, which are exact; the "where" is
  statistical.

## Against the console

The author's research (2026-11-24, not measured here): from the system UI to the game, cold boot,
45-65 s on average with an SSD, over 75 s from a USB device. That figure includes the storage
time; the board's 160 s to the first flip had none (warm cache). With CPUs of the same family,
the title very likely does more CPU work here than on the console: the next check is the
container's size.

## The container's size and where it lives (run `prof3`, 2026-11-24)

Run `prof3` (warm, headless, 240 s, dmesg empty), the samples with the 16 general registers
(2026-11-24). In the loop at `+0x2bb4220`, r13 counts down from the container's size to the insert
point (rbx + 1, in r15) and r12 is the array: 24 samples in the loop, sizes 0x33a to 0x3889
(826 to 14,473 elements), four containers in turn (r8 0x2011309430, ...470, ...4d0, ...500, each
growing to thousands of elements). Every one of the 24 arrays (r12), and the container records
themselves (r8), lie in direct memory mapped from a **VRAM BO** (the run's `[memory] mapped
direct` lines: type 11, "1 BO(s), 1 in VRAM").

- A shift of thousands of 8-byte pointers per insert, thousands of inserts per container, is
  well under a second in cached memory. The CPU reads a VRAM BO on this board at 107 MB/s
  against 13,710 MB/s for cached memory, 128 times slower (`system/bench_cpumem`,
  `20261108-165953-system`, `docs/BOARD-FACTS/scanout-formats.md`), so the same loop costs
  minutes. That fits the loader thread's ~100 s in this loop (an estimate from the sample share,
  not a measurement of the loop).
- This is the known deviation of `docs/PS5-ALIGNMENT.md` ("Direct memory past the GTT's edge is
  VRAM, which the title's CPU reads uncached"): the console has one pool, all of it read through
  the CPU's caches. The decided fix is "Step 2 of the GTT ceiling" (`docs/DECISIONS.md`
  2026-11-23, option 1C: a small VRAM carve-out with `ttm.pages_limit` raised), prepared, not
  run (author's run; measurements M1 and M2 first, no sudo).
- Not shown: that the other busy phases (the main thread alone to 40 s, the 12 workers at
  165-215 s) are VRAM-bound too; their samples were not checked against the mappings.

## Next checks (not done)

1. ~~The author's account of the title's load time on a PS5~~: above.
2. The size of the container the shift loop walks (`r13d`, the element count, at `+0x2bb4220`):
   a sample of the registers, not only the PC, would say whether it is thousands or millions.
3. The cold run (`prof2`, after a boot) with --profile, to split the cold load into storage and
   CPU.
