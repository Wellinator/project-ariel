# Title E's frame drops in the world: the main thread in the long frames (2026-12-05)

Part of [Title E's frame drops in the world](../title-e-movement-drops.md).

## The main thread's yield loop is the title's own frame cap (static reading, 2026-12-05)

Read from the title's modules, not run (`docs/SESSION-CONTROL.md` 2.3; offsets are image
offsets, load base 0). The sampled site `libc.prx+0x4f29` is the return address inside the
title libc's `_Thrd_yield` (export NID `exNzzCAQuWM`; it calls `scePthreadYield`). Its caller,
`eboot.bin+0x1119900..0x1119912`, is a loop inside the large body of a virtual method
(`0x1117750..0x111a440`, called directly from `0x1117720`, which is the vtable entry; "per-frame" is
our reading of it): it yields, reads `_Xtime_get_ticks` (the title libc's `gettimeofday`
in microseconds) and repeats while less than 1,000,000 / N microseconds have passed since a
timestamp it keeps in one static global, written only by that method, at the end of every
frame (a first-run path, under a one-time guard, sets it once). N is an integer read through a
virtual lookup (id 0x215; that it is a settings object is our reading); the cap is skipped when
N <= 0, when one of three fields of the method's own object says so (+0x478, +0x47c, +0x484), or
when a static pointer is null. No other thread and not the GPU writes what the
loop reads: **it is a frame-rate cap measured on the wall clock, not a wait for a job, a fence
or a flip.** The profile counts yield samples by the libc frame only and the eboot calls
`_Thrd_yield` from 192 sites; that the samples are this loop rests on the 29 of 29 full stacks in
main1 / main2, all at `eboot.bin+0x1119905`. N is not known: not read on the board or statically.
Under `--profile` the menu's intervals (about 5.6 s each) hold 284-305 flips, about 50-55 fps,
with the main thread in the loop most of the time; those runs had no controller, and their
53.8-54.0 fps went with the SDK pad's rescan ([churn-and-lock.md](churn-and-lock.md), "With the controller attached");
with a controller the menu paces at 60.0-60.1 fps, which fits N = 60 but does not prove it (N
above 60 would be bounded by the display's 60 Hz the same way).

What follows: when the main thread is seen in the loop, its frame's work is done early; when it
is not, the frame's own work (title code and what it calls) took the time. Ariel's
`gettimeofday` reads `CLOCK_REALTIME` with `clock_gettime` (`system/libs/kernel_time.c` `read_tod`),
and the board's clock source is `tsc` (read over ssh, 2026-12-05); that glibc then serves it from
the vDSO with no system call is an inference from glibc and the kernel, not measured here.

In main1's profile intervals (columns cores, user, system) the settling is where the process's
**user** time jumps: 18.6-42.1 s per interval (72-100 s; about 5.6 s each, 3.7-8.2 cores busy)
against 2.4-2.6 s in the menu, while its system time stays at 2.5-3.8 s (3.2-3.4 s in the menu,
where the main thread yields most of the time); 42-113 thousand minor and 9.7-31 thousand major page
faults per interval against almost none in the menu; the streaming pool at 250-643 % CPU. So the
settling is work in user space on four to eight cores (the title's code and Ariel's in-process
functions together: the profile's user time does not split them), not time in the kernel. The main thread's CPU 10 is outside the pool's mask (0xff, CPUs 0-7; five other
title threads and Ariel's unpinned threads can run there, [churn-and-lock.md](churn-and-lock.md), "The game's main thread"), yet its frame's work grows. What slows it is not measured: work the
title gives the main thread while it streams, the page faults it takes itself, or the shared
caches and memory bandwidth under eight busy cores (on the PS5 the same work shares the same
kind of CPU, so the last would be the console's cost too).

## Reading

In both runs the drops go with the bursts of direct memory churn and, in walk2, with the TLB
shootdowns they bring: with and without the player moving (the post-load settling), and not
with movement alone (quiet stretches at 60 fps). This is a correlation. A burst is also the
title's own streaming work (its pool threads at 2.8-4.6 cores in walk1, up to 5.1 in walk2), and these runs do not separate
Ariel's cost per call from the title's work.

Run walk3 names one Ariel cost on the frame's path: the submission's address checks wait for the
memory lock the churn holds, and the drops grow with that wait. That the PS5 has no such wait is
an inference, with no source: the console's `sceAgcDriverSubmitDcb` is a kernel call whose checks
are not documented in this project. The walk of the buffer on the CPU is Ariel's own form, as
AnyPS5 does it (level 3; `docs/PS5-ALIGNMENT.md`, the jump row), and the per-address lookup under
the memory calls' lock is Ariel's alone. Removing the wait (walk4, walk5) removed about half of the
drops or more: on these two runs against three, the wait was a cause, not only a correlate.
With the per-call count off too (walk8, walk9), the walk runs at 99.9 % of 60 fps; what is left
is the 40 s after the world load (93-94 %), with the main thread busy in the title's own code.

## What the main thread does in the long frames (kernel trace and stack samples, 2026-12-05)

Three more runs of the walk route, the controller attached, exit 0 by `end`, the one known
not-supported line, the kernel log empty in mtrace2 and mtrace3 and with one line in trace1 (the
kernel's debug print of a thread's greatest stack depth, not an error; trace1 ran the binary
from before the diagnostic below was added): `run-20261205-trace1` (the kernel's tracer next to the run,
no `--profile`), `-mtrace2` and `-mtrace3` (`ARIEL_MAIN_TRACE_MS=10`, no `--profile`). Their
post-load rows are the baseline's: 2,235 / 2,248 / 2,244 flips of 2,400 in CSV 55-95 s with 23 /
20 / 18 pictures held 2+ vblanks (walk8-walk12: 2,240-2,269 and 18-20), so neither measurement
moved what it measured.

**Where the pictures are lost.** In walk8-walk12 and trace1 the holds of 4 or more vblanks
after the world load lose 116-151 vblanks per run, in two events every time: a group of 6-9
holds of 4-22 vblanks as the world appears (CSV 56-60.3 s), and one hold of 42-57 vblanks (0.7 to
0.95 s) with two to four smaller holds next to it (in most runs one of 7-9 vblanks within a
second before it), at a time that moves from run to run (CSV 61-78 s). The rest of the 40 s is close to 60 fps.

**The kernel trace** (`private/work/titleE/board/trace.sh`, `tracewin.py`, local; tracefs
events `sched_switch`, `sched_wakeup`, `page_fault_user`, the system calls but `sched_yield`,
clock `mono`; complete on every CPU for the window's first 12.5 s, CSV 59.2-71.7 s, the buffers
full after that). It holds the large hold: 964.7 ms between two submits (57 vblanks). In it the
process's main thread ran 753.9 ms and was outside its frame-cap loop for all of it, was blocked
185.0 ms in `futex`, was preempted 13.5 ms (kernel threads of its CPU), spent 44.9 ms in `ioctl`,
`mremap`, `mmap` and `munmap` together, and took 897 page faults (876 in the render node's
mapping, the direct memory). Over the 7 intervals of 25 ms or more (1.55 s) it ran 76.8 % and was
blocked 21.1 %; over the other 657 it was in the cap's yields 75.1 % of the time.

**The stack samples** (`ARIEL_MAIN_TRACE_MS=10`: the watch thread samples the main thread nine
times per tick; measured from the samples' own times they are 11.3 ms apart (median) with a
21.3 ms gap at each tick's end, about 81 a second, each sample costing about 1.3 ms over its
10 ms sleep, `system/loader/ariel_run.c` `main_trace`; table: `private/work/titleE/mtracewin.py`,
local). The submit intervals of 50 ms or more after the world load: 13 / 15 (2.71 / 2.84 s),
223 / 235 samples:

| the main thread at the sample | mtrace2 | mtrace3 |
|---|---|---|
| the title's own code (its executable) | 39.0 % | 35.7 % |
| the title's libc | 24.2 % | 22.6 % |
| not running (sleeping) | 15.2 % | 21.3 % (and 0.9 % in state D) |
| the title's UI middleware module | 4.0 % | 6.0 % |
| the host libc | 4.5 % | 3.4 % |
| system calls (`ioctl`, `mmap`, `mremap`, `munmap`, `getdents64`, others) | 4.9 % | 4.7 % |
| Ariel's own code and the host's thread functions under it (get-specific, thread id, TLS) | 4.5 % | 1.7 % |
| the frame cap's yield | 1.3 % | 1.7 % |

(The table's 14 most sampled places, 218 of 223 and 230 of 235 samples; the rest is single samples.) The title libc samples are in `memcmp`
and the unnamed export after it, `strcmp`, `memcpy`, `memset` and `strlen` (the nearest export
below each sampled address; mtrace2). Outside the long intervals the same thread is in the cap's
yield 48.5 / 51.1 % and in the title's code 33.7 / 32.6 %.

**The "major" page faults are not storage reads.** The process counts 9.7-31 thousand major
faults per profile interval with no storage read. On linux v6.18 a CPU fault on a TTM buffer
object takes the object's reservation lock with a trylock; when the lock is held the fault waits
for it and is retried (`drivers/gpu/drm/ttm/ttm_bo_vm.c:127-143`, called from `amdgpu_gem_fault`,
`amdgpu_gem.c:163`), and a retried fault is counted major (`mm/memory.c:6386`,
`FAULT_FLAG_TRIED`; lines of the v6.18 tag, the board runs 6.18.62). The direct pool is one such object made `VM_ALWAYS_VALID`, whose reservation
is the GPU VM root's (`amdgpu_gem.c:477-483`). The board's own counter agrees: `pgmajfault` in
`/proc/vmstat` stayed at 0 for the whole of trace1, sampled every 2 s, and the reclaim counters
(`pgscan_*`, `pgsteal_*`) did not move. So these faults are not reads; that they are waits for that lock is inferred from the source
and the counter, not measured, and TTM's other retry (an object being moved,
`ttm_bo_vm_fault_idle`) was not excluded; the
time lost in them is not measured (the trace has a fault's start only), and which other paths
hold the lock (submission, address-space operations) was not read. Free memory in that run:
626-724 MB available (`MemAvailable`, sampled every 2 s) with the pool made and the trace's
buffers at 393,262 kB (the tracer's `buffer_total_size_kb`). The script had first asked for 48 MiB
a CPU and 256 MiB on the main thread's, 976 MiB, which left 152 MB available at its setup
reading; the buffers were made smaller by hand over ssh (16 MiB a CPU, 144 MiB on that CPU)
before the traced window began, which the run's files do not record.

**`--profile` weighs on this thread.** Run `-mtrace1` (the same samples with `--profile`): 2,019
flips and 74 held in CSV 55-95 s, and 58 % of the long intervals' 462 samples inside Ariel's
own code (the get-specific and thread-id functions), against 1.7-4.5 % without it. The per-call timing is what the
samples then see: `--profile`'s shares of those functions are not their cost.

## Reading of the long frames

The pictures lost after the world load are lost while the main thread executes: the title's own
code and its libc's compare and copy functions take about 60 % of the samples in the long frames,
waiting 15-22 %, Ariel's own code, the system calls and the host libc together 10-14 % (the
table's rows: 13.9 and 9.8 %). That the
console shows the same pause at this point of the title is an inference (the same code on the
same kind of core), with no measurement of a PS5 here. Not judged: what the thread waits for
in its 185 ms of `futex` (which lock, and who holds it); the first group of holds, which the
kernel trace did not cover; the time inside the page faults; the few holds while walking (4-5
per run).

## What the main thread waits for in the long frames (kernel trace, run trace2, 2026-12-05)

Run `-trace2`: the walk route without `--profile`, the kernel tracer on from the route's line 14
(CSV second 55.0, before the world appears) for 30 s, with the other threads' `futex` calls, the
wakeups of other threads and the frame cap's yields left out, and a kprobe pair on
`handle_mm_fault` (entry and return: the time inside each page fault of every thread of the
process). The buffers (24 MiB a CPU, 384 MiB) filled on eight CPUs; the trace is complete for
the first 13.9 s (CSV 55.0-68.9 s, to the last event of the first CPU that filled), which holds
both events of this run: the first group (11 submit intervals of 25 ms or more, 1,699 ms, CSV
56.0-60.1 s) and the large hold (824 ms, 49 vblanks, CSV 60.8 s) with the long intervals after it (11
intervals with the hold itself, 1,404 ms; six of them single-vblank intervals of 25-28 ms at CSV 64.7-68.9 s). The run against the untraced ones: 2,238 flips and 20 held in CSV 55-95 s
(2,240-2,269 and 18-20), 4,197 and 3 walking, exit 0, one not-supported line as before, kernel
log empty. One traced run: the shares below have no second run.

The main thread in those intervals (system-call times are entry to exit; a fault's time is
`handle_mm_fault`'s):

| | first group (1,699 ms) | large hold and later (1,404 ms) | the other 653 intervals (10,804 ms) |
|---|---|---|---|
| off the CPU (blocked or preempted) | 20.6 % | 20.0 % | 8.6 % |
| `futex` on Ariel's memory lock `g_mem` (waits and wakes) | 6.9 % (118 ms) | 16.9 % (237 ms) | 5.4 % |
| `futex` on other words | 11.6 % (197 ms) | 0.1 % | 0.2 % |
| `ioctl`, `mmap`, `mremap`, `munmap`, `madvise`, `mprotect` | 5.7 % | 5.2 % | 1.8 % |
| other system calls | 3.3 % | 1.1 % | 0.0 % |
| inside page faults | 3.8 % (65 ms) | 2.0 % (28 ms) | 0.8 % |

**The lock the main thread sleeps on is Ariel's memory lock.** Of its 3,966 `futex` waits in the
long intervals, 3,933 are on one word, at `ariel-run`'s `.data` +0x400, which is `g_mem` in the
binary that ran (`nm`: `0x277400 d g_mem`, the `.data` section at 0x277000): 345.6 ms of the
3,103 ms (11.1 %), no wait longer than 1.2 ms. The wakeup that ended a wait came from one of the
seven streaming pool threads for 316.1 ms of them (91.5 %; 34.7-54.9 ms a thread), from a
rendering pool thread for 15.9 ms, the server thread 12.3 ms, others or none seen 1.2 ms; that the waker is
the thread that held the lock is inferred (the trace has no lock acquisitions). The word at the
same `.data` offset in trace1 (a binary one commit older and not kept, with the same map layout:
the symbol there is assumed): 316.4 ms in 2,305 waits, 20.4 % of the 1,547.8 ms of its seven long intervals inside that trace's
complete 12.5 s (the three after it carry no event of the main thread). The main thread makes memory calls of
its own in these frames (about 14,300 memory system calls in the 3.1 s) while the streaming
threads make theirs under the same lock: it is held 82-461 ms a second in the `[memory]` lines
of run seconds 57.6-59.7 and 304-657 ms in those of 60.7-69.7 (of that, the host's calls 198-390
ms and the clear of reused pages 89-245 ms; the lines' run seconds were not aligned to the CSV's
here).

**The other waits are the title's own.** In the first group: one wait of 151.8 ms on a word in
the heap (a lock or condition object Ariel made for the title; the trace does not say which
kind), ended by a rendering pool thread, which in that time took 1,601 page faults and spent 21
ms in memory system calls; and two timed waits that ran to their timeouts (15.1 and 30.1 ms).
The large hold has almost none: it was blocked 110.2 ms, 100.9 of them in `futex` (2.1 ms of
`futex` on other words in that whole column), and it ran 698.9 of its 824.3 ms.

**The page faults cost little.** The main thread spent 92.8 ms inside `handle_mm_fault` in the
long intervals (3.0 %; 18,976 calls, none longer than 0.59 ms), all but 0.3 ms on the direct
pool's mapping. Every fault on the pool is taken at least twice: the first
attempt, under the per-VMA lock, is refused and taken again under `mmap_lock` because the driver's
mapping has no `map_pages` (`mm/memory.c:3598-3606` `vmf_can_call_fault`, called from the shared
fault at `:5776`; `amdgpu_gem.c:189-194`, linux v6.18; the entry's flags are 0x1255, with
`FAULT_FLAG_VMA_LOCK`). In the trace 10,331 of the main thread's 18,976 calls returned
`VM_FAULT_RETRY`, for 8,645 faults taken (the `page_fault_user` events count 8,641): 70 of them (anonymous memory and the heap) were never refused, 8,575 on the pool are
that first refusal, which leaves 1,756 further retries (one for 20.5 % of the pool's faults; the
same 1,756 calls enter with `FAULT_FLAG_TRIED`, flags 0x275). Those are
the ones the process counts as major: the x86 fault path sets `FAULT_FLAG_TRIED` on a retry
under `mmap_lock` (`arch/x86/mm/fault.c:1411`) and not on the per-VMA one unless it was major
already (`:1344-1346`). The retried calls together took 27.3 ms of the main thread's long
intervals (0.9 %). The reservation lock's wait, inferred above, is not bounded by that: on the
attempt after a retry `ttm_bo_vm_reserve` waits for the lock inside the call
(`ttm_bo_vm.c:132-147`); its bound here is the whole fault time, 92.8 ms. That the 1,756 are the
faults counted major comes from the source and was not checked against the process's count.

## Reading of the waits

Measured in one run: in the frames that lose pictures the main thread is on the CPU about 80 %
of the time, and what Ariel and the host add around the title's direct memory calls is the
`futex` calls on `g_mem` (11.4 % with the wakes: 6.9 % in the first group, 16.9 % from the large
hold on; the waits alone 11.1 %), the host's memory
system calls (5.5 %, every `ioctl` counted, the submission's too) and the page faults (3.0 %), together about a fifth; the time the thread
spends in Ariel's own code on the CPU (the clear of reused pages, the tables) is inside the 80 %
and is not split by this trace (the stack samples above: 1.7-4.5 %). Removing all of it would
not remove the pauses: the large hold ran 698.9 ms on the CPU, about 650 ms of it outside system
calls and faults.

- For the main thread's own faults a map populated at once (`MAP_POPULATE`) is not worth a
  switch: they are 3 % of these frames. The other threads' faults were not judged (below).
- The memory lock's hold is the larger of Ariel's parts. Its two pieces are the clear of reused
  pages and the host's calls (`mmap`, `mremap`, `munmap`, the GPU VM `ioctl`), both made under
  the lock. How the console orders these calls among threads was not read.

Not judged: a second traced run; the other threads' time in faults, the streaming threads'
above all, and how much of it falls inside the memory lock's hold (not measured: this
trace has no other thread's `futex` calls); CSV seconds after 68.9 (the buffers); which title object the
151.8 ms wait is on; the holds while walking.

## Next

1. The memory lock's hold in the streaming bursts (304-657 ms a second): section 2.5 of
   `docs/SESSION-CONTROL.md` first (what the console's kernel serializes between two threads'
   direct memory calls, from sources), then the clear of reused pages outside the lock as the
   first candidate (the block is the caller's alone from its insertion to the call's return),
   measured with two runs before and two after: the main thread's wait in the long frames and
   the pictures held.
2. Older candidates, still open: the 8,200 lookups per frame in the submission; the host's calls
   per map, under the lock (45.95 us a map call on average over run mtrace2's 197,874, its
   end-of-run table).
