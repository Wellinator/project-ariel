# Title E's frame drops in the world: the direct memory churn and Ariel's locks (2026-12-05)

Part of [Title E's frame drops in the world](../title-e-movement-drops.md).

Measured 2026-12-05 on the board, headless, with a real controller attached (so the SDK pad does
not rescan `/dev/input`, see `../title-e-load-stalls.md`, "Reading of the main-thread runs"). The
route script (`private/work/titleE/route-walk.pad`, local) loads the world, waits about 28 s,
stands about 10 s, walks forward about 60 s with two camera turns (the stick re-sent every
~10 s), then stands about 25 s. ariel-run at the 2026-12-05 commit with `--profile` and `--perf-csv` (one row
per flip: submit time, vblanks held, GPU time). Runs `run-20261205-walk1.*` and `-walk2.*`
(local): exit 0 by `end` after 181 / 184 s, the one known not-supported line, kernel log empty
in both. Run walk2 also sampled every 2 s `/proc/interrupts` (TLB shootdowns `TLB:` and
function-call interrupts `CAL:`, summed over the 16 CPUs) and the process main thread's context
switches (`private/work/titleE/board/samp.sh`, local).

**Time bases.** The CSV and the samples are CLOCK_MONOTONIC; times below are seconds from the
CSV's first submit. The [memory] 1 s lines carry run time: placed on the CSV by the [profile]
lines (run time and flips so far, the same flips the CSV rows count), run time = CSV time + 1.44
(walk1) / + 1.41 (walk2), the profile lines' spread 0.95 s. Per-second table:
`private/work/titleE/churnwin.py LOG CSV [SAMP] [T0 T1]` (local).

## With the controller attached, standing is 60 fps

The menu, and standing in the world once the churn below has stopped: 300 flips per 5 s
bucket; frame pacing over the last 960 flips 60.0-60.1 fps, p99 16.67 ms, no picture held more
than one vblank. The headless runs before (no controller, run-20261205-main1 / -main2) had
53.8-54.0 fps and p99 116.67 ms there: the ~1/s holds went with the controller's rescan.

## The drops go with the direct memory churn, second by second

Seconds from the world load (CSV 55 s) to the end, split by the [memory] line's allocations in
that second (churn: 500 or more; quiet: under 200):

| | walk1 | walk2 |
|---|---|---|
| churn seconds | 73 | 73 |
| of them with no picture held 2+ vblanks | 20 | 12 |
| pictures held 2+ vblanks in them | 235 | 280 |
| allocations per second, MiB per second | 510-4,036, 118-8,696 | 544-4,222, 70-10,281 |
| memory lock held per second (of it: clear, kernel) | 63-612 ms (11-324, 42-307) | 39-659 ms (8-360, 28-302) |
| quiet seconds | 51 | 54 |
| of them with no picture held 2+ vblanks | 48 | 51 |
| pictures held 2+ vblanks in them | 5 | 10 |
| allocations per second | 24-154 | 25-193 |
| memory lock held per second | 12-27 ms | 6-26 ms |

(Each run's last row is a partial second: 37 / 33 flips. The quiet seconds with held pictures
are next to a burst: walk1 59.6, 104.7, 138.7 s; walk2 101.8, 140.9 s, and 154.9 s inside one.
Seconds with 200-499 allocations are in neither class: walk2 59.3 s, 344, 3 held. The offsets'
0.95 s spread means a second at a burst's edge may be classed one second off. The walk2 sample at
53.9-55.9 s, before the cut, covers a churn second, 1,531 allocations, with 335 shootdowns per
second: one point at the load's end where churn did not bring them.)

The churn comes in bursts: after the world load through the settling wait (walk2 55-92 s, with
no stick input: 0-61 flips per second, the player not moving), while walking (102-113, 140-161
s), at the first camera turn (120-125 s); between them it falls to about 60 allocations per
second and the frames to 60. In walk1 the player's view did not change between frames 7 and 8
(10 s apart, after the first turn; looked at for navigation only) and that stretch is quiet.

**TLB shootdowns** (walk2, per 2 s sample, each classed by the [memory] seconds it covers):
5,124-19,673 per second in the 29 samples whose seconds are all churn, 14-227 in the 23 whose
seconds are all quiet; the 11 samples covering both are between, 1,374-14,057 (1,374 at
138-140 s, 60 flips and none held, the start of the last burst). Function-call interrupts
follow them (1,272-1,605 per second quiet, up to 21,336). The releases are 426-3,913 per
second in the bursts, and each cycle also has one `sceKernelReserveVirtualRange` "over memory in
use"; both change mapped pages, and which of the two causes the shootdowns was not separated.

**GPU time per frame** stays at 1.7-3.7 ms in every part (a 16.7 ms frame): the drops are on the
CPU side, in the time between the title's submissions.

**Who waits on the memory lock**: the streaming pool threads (walk1 149-151 s run time: 110-180 ms
per second of wait over 7,000-10,000 calls); the game's main thread is not among the top three
waiters.

## The game's main thread

The process's main thread, renamed by the title, mask 0x400 (CPU 10), priority 256. In walk1's
walking intervals its own time in Ariel's functions is about 2.1 of 5.5 s (interval ending at
152 s run time: scePthreadYield 0.86 s, scePthreadMutexLock 0.42 s at 1.3 us a call,
sceKernelAllocateMainDirectMemory 686 calls at 128 us, sceKernelMapDirectMemory 686 at 86 us);
the rest is title code. It is observed at its yield site 5-12 times of 50 walking, 19-29
standing. walk2's samples: voluntary context switches 5-250 per second quiet, 150-1,555 in the
bursts; involuntary 1,361-6,038 per second, highest when standing (its yield loop gives the CPU
to another runnable thread, which counts as involuntary). So other threads do run on CPU 10:
five title threads were created with mask 0x400 too, and Ariel's own threads have no mask.

## Checked

- **The CPU topology.** The board has 16 logical CPUs with SMT siblings adjacent (0-1, 2-3, ...;
  `/sys/devices/system/cpu/cpu*/topology`, read over ssh). Ariel maps PS5 mask bit i to Linux
  CPU i: the streaming pool (0xff) is on cores 0-3, the rendering pool (0x1b00) on CPUs 8, 9, 11
  (12 absent), the main thread on CPU 10 with its sibling CPU 11 a rendering one. Whether the PS5
  numbers SMT siblings the same way was not checked against a source.
- **The CPU clock.** acpi-cpufreq, governor `userspace`, 3.2 GHz on every policy (3.49 GHz seen on
  busy CPUs: the boost; read over ssh).
- **Not checked: thread priorities.** Ariel records the title's priorities (main 256, streaming
  700) and policies but does not apply them. CPU 10 is not in any streaming thread's mask, but it
  is shared with the other 0x400 threads and Ariel's own.

## The submission waits on the memory lock (run walk3)

`sceAgcDriverSubmitDcb` took 2.9-3.3 ms a call in the quiet stretches of walk1 and walk2 and
5.3-8.4 ms in the intervals whose flips dropped ([profile] tables, 5 s intervals). The call
checks every address a command buffer names (`ariel_gpu_range`, `system/libs/agc_submit.c`
`gpu()`), and each check takes the memory lock `g_mem`, the one the streaming threads hold for
the churn. That wait was not measured: the 2026-12-05 commit adds it to the [memory] 1 s line ("GPU range
checks waited ... over N call(s), the longest check ...").

Run `run-20261205-walk3.*` (local; 2026-12-05, the same route, `--profile --perf-csv`; exit 0 by
`end`, the one known not-supported line, kernel log empty; run time = CSV time + 1.43 s, the
profile lines' spread 1.2 s). From CSV 55 s to the last whole second:

| | churn seconds | quiet seconds |
|---|---|---|
| seconds, of them with no picture held 2+ vblanks | 72, 13 | 51, 48 |
| pictures held 2+ vblanks | 285 | 6 |
| the checks' wait for the lock per second | 0.0-501.2 ms | 7.3-18.5 ms |
| the longest single check | up to 6.72 ms | up to 0.58 ms |
| checks per second | 0-664,479 | 483,652-677,399 |

About 500,000 checks a second once the world is up: about 8,200 per frame, each a lock and a
tree lookup. In the quiet seconds the "wait" is 15-35 ns a check: the cost of taking a lock no one
holds, and the two TSC reads of the measure itself (about a million a second, always on, on the
submitting thread), not contention. Over the 107 seconds with more than 300,000 checks, the held pictures per second
against the checks' wait: Pearson r 0.75 (against the allocations 0.58, against the time the
lock was held 0.72). By the wait:

| checks' wait per second | seconds | flips per second, mean | held 2+ per second, mean |
|---|---|---|---|
| 0-50 ms | 55 | 59.8 | 0.1 |
| 50-150 ms | 28 | 55.8 | 3.6 |
| 150-300 ms | 18 | 52.0 | 6.0 |
| 300-600 ms | 6 | 50.0 | 6.8 |

The wait lies on the thread that submits (the checks run inside the title's
`sceAgcDriverSubmitDcb`, before it returns): the submitting thread loses it, which is read
here as lost from the title's frame (not measured against the frame's time). In the
first churn seconds after the load (CSV 55-66 s) the checks are fewer (0-14,148 a second: the
world not yet drawn) and the drops there are not this wait.

## The checks off the memory lock (runs walk4, walk5)

The 2026-12-05 commits: `ariel_gpu_range` takes a lock of its own (`g_tbl`), which a memory call
holds only around each change to the table of mappings, not during a clear or a kernel call; a
check whose answer is not "all direct memory" is asked again under `g_mem` (the old answer). Runs
`run-20261205-walk4.*` (2026-12-05) and `-walk5.*` (2026-12-05), the same route and options; exit 0 by
`end`, the one known not-supported line, kernel log empty, no "not GPU-visible" or userptr stop;
walk5 asked no check again (the logs do not carry the commit: walk4's build is placed by the
files' times, after the 2026-12-05 11:45 commit and before the 2026-12-05 11:59 commit; walk5's by its line's "asked again" field). From
CSV 55 s to the last whole second (`dropsum.py`, local), but for the last column, which is every
[profile] interval of the run:

| run | code | pictures held 2+ vblanks | seconds under 58 flips | churn seconds: held, flips mean | checks' wait per churn second | `sceAgcDriverSubmitDcb` per call, by 5 s interval |
|---|---|---|---|---|---|---|
| walk1 | 2026-12-05 08:28 | 240 | 41 | 235, 52.7 | not measured | 2.9-7.2 ms |
| walk2 | 2026-12-05 08:28 | 293 | 52 | 280, 51.0 | not measured | 2.9-8.4 ms |
| walk3 | 2026-12-05 11:27 | 292 | 48 | 285, 51.0 | 0.0-501.2 ms | 2.8-9.6 ms |
| walk4 | 2026-12-05 11:45 | 88 | 19 | 86, 54.3 | 0.0-15.2 ms | 2.8-4.2 ms |
| walk5 | 2026-12-05 11:59 | 137 | 22 | 135, 53.7 | 0.0-14.2 ms | 3.0-4.4 ms |

(The window is 121-126 seconds in each run; the quiet seconds hold 1-10 pictures in all five.)
The held pictures fall by 43-70 % (137 against 240 at the least, 88 against 293 at the most),
the seconds under 58 flips by 46-63 %,
and the submission's time per call no longer grows in the churn. The drops are not gone: the churn
seconds still average 53.7-54.3 flips against 59.9 in the quiet ones.

## The per-call count off (runs walk6-walk9, without --profile)

What was left after the checks' fix lay mostly in the 40 s after the world load, with the player
standing (CSV 55-95 s); the walk (95-165 s) was near 60 fps. Without `--profile` (runs
`run-20261205-walk6` / `-walk7`, 2026-12-05, `--perf-csv` only) that stretch is better than with it
(2,162-2,166 flips of 2,400 against 1,999-2,026 in walk4 / walk5): the profile (its timers, its
samples of the main thread every 100 ms, its reads of /proc) costs the title time there; the
count alone is measured below. In the world load's lowest-flip interval (walk5, the `[profile]`
line at 76 s run time, covering 71-76 s, 145 flips) the game's main thread
ran 94 % of a CPU, its time in Ariel's functions 1.6 of 5 s, through about 15 million calls in
the 5 s (scePthreadGetspecific, scePthreadGetthreadid, the rwlock, gettimeofday, yield).

Every Ariel call counted its function's calls and time, and the calls' total, with atomics on
lines every thread writes (`system/libs/process.h`, ARIEL_CALL). A micro-benchmark on the board
(`private/work/titleE/callbench.c`: one function, a TLS read, called in a loop, 5 million calls a
thread; the figure is a thread's wall time over its calls): 2.1-2.3 ns a call
without the count; with it 22 ns on one thread, 46-118 ns on 2, 231-332 ns on 4, 399-493 ns on
8. The 2026-12-05 commit counts and times only with `--profile` or `ARIEL_CALL_TIME=1`. Runs
`run-20261205-walk8` / `-walk9` (2026-12-05, the same route and options as walk6 / walk7; exit 0 by
`end`, kernel log empty):

| run | code | CSV 55-95 s: flips (of 2,400), held 2+ | CSV 95-165 s: flips (of 4,200), held 2+ |
|---|---|---|---|
| walk6 | 2026-12-05 11:59 | 2,162, 31 | 4,185, 15 |
| walk7 | 2026-12-05 11:59 | 2,166, 31 | 4,191, 9 |
| walk8 | 2026-12-05 13:27 | 2,240, 19 | 4,195, 5 |
| walk9 | 2026-12-05 13:27 | 2,255, 19 | 4,195, 4 |

The walk is at 99.9 % of 60 fps; the world load's settling gains 74-93 flips (3-4 %) and loses
12 held pictures, at 93-94 % of 60 fps. (No run without `--profile` was made before the 2026-12-05 commit, so
the checks' fix is measured on the profile runs above, the count's on these.)

## The rwlock's reader path (runs walk10, walk11)

In the settling's `[profile]` intervals (walk5, 76-91 s run time) the title's threads take about
7.4-8.7 million rwlock read locks and as many unlocks in each 5 s, the main thread 0.7-1.8 million, and
each went through the lock's mutex. The 2026-12-05 commits give the rwlock FreeBSD libthr's urwlock
reader path (one atomic word; `research/libkernel-spec/threads_sync_objects.md`): a read lock or
unlock is one compare-and-swap unless a writer owns or waits for the lock. Runs
`run-20261205-walk10` / `-walk11` (2026-12-05, before the 2026-12-05 commit's fixes, which touch only the rare
wake path and destroy; the same route and options as walk8 / walk9; exit 0 by `end`; the kernel
log empty in walk10, one informational stack-depth line in walk11):

| run | code | CSV 55-95 s: flips (of 2,400), held 2+ | CSV 95-165 s: flips (of 4,200), held 2+ |
|---|---|---|---|
| walk8 | 2026-12-05 13:27 | 2,240, 19 | 4,195, 5 |
| walk9 | 2026-12-05 13:27 | 2,255, 19 | 4,195, 4 |
| walk10 | 2026-12-05 14:16 | 2,261, 18 | 4,196, 4 |
| walk11 | 2026-12-05 14:16 | 2,245, 18 | 4,198, 2 |

Within the runs' noise (2,240-2,255 against 2,245-2,261): the rwlock was not what keeps the
settling under 60 fps. The change stays as the PS5's lock model (FreeBSD's), not as a measured
gain.
