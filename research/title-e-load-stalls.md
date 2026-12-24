# Title E's frame-rate dip at the world load: the memory lock measured per second

Measured 2026-12-04 on the board, ArielOS, headless (the 60 Hz vblank clock), title E driven by
`ariel-run --pad-script` with the same route each run: main menu, worlds list, the saved world,
a short walk, about 30 s standing still, `end`. Build: the title-e tree at the step that added
the lock figures to the `[memory]` aggregate line (`system/libs/kernel_direct.c`
`mem_aggregate`). Logs: `private/games/<title E>-logs/run-20261204-lock1.*` and `-lock2.*` (exit
0 by `end`, dmesg empty in both, the same one not-supported line as run-20261204-script1).
Table made by `private/work/titleE/lockwin.py` (local).
Build provenance: the runs used the title-e working tree as committed in the step's commit for
`system/libs/kernel_direct.c` (built from the tree before the commit; the test file changed after
the runs, and one comment of the library); the run log does not print the deployed commit (an open nit).
The held figures were cross-checked on the board: summed over a run's `[memory]` lines they equal
the phase table's non-wait time (16,105 against 16,109 ms in lock1, 15,342 against 15,348 in
lock2: the windows neither lose nor double-count; the phase ticks themselves are the phase
table's, checked when it was built).

## What the line carries

Each 1 s `[memory]` line ends with `t=` (seconds since the process started: the same base as the
summary's "flips shown in each 5 s since the run started"; both are taken by a constructor at
load), the wait for the memory lock `g_mem` of the five timed calls (allocate, map, release,
reserve, munmap) in that second (in all, the longest, the three threads that waited longest, how
many threads called) and the time those calls held the lock, by phase. Not counted: g_mem's other
takers (MEM_LOCK without MEM_OP, e.g. `ariel_direct_bo_at`; the GPU worker's quarantine drain,
which only tries the lock and never waits). `test_kmem` 13w checks the figures against a 200 ms
hold (control `test_kmem_m23`, the wait not charged, fails).

## Per 5 s, two runs

Buckets of the flips line; the lock figures are the 1 s lines whose end falls in the bucket (each
line covers the second before its t=, so a bucket's edge is off by up to 1 s). "Main thread":
the title's main thread's own wait when it was among the three longest of a second (a floor).

| t (s) | flips lock1 / lock2 | allocations | lock wait, ms per 5 s | held, ms per 5 s | main thread's wait, ms |
|---|---|---|---|---|---|
| 50-60 (menu) | 271, 268 / 270, 270 | 1-297 | 0.0-0.4 | 0-16 | 0 |
| 60-65 (load starts) | 255 / 242 | 2,117 / 3,255 | 1.5 / 170.6 | 110 / 235 | 0.1 / 0 |
| **65-70 (dip)** | **161 / 169** | 12,045 / 11,777 | 799 / 641 | 1,249 / 1,267 | 18.6 / 25.6 |
| **70-75 (dip)** | **168 / 163** | 15,229 / 16,294 | 1,310 / 1,624 | 2,083 / 2,201 | 45.0 / 88.9 |
| 75-80 | 253 / 262 | 16,266 / 15,785 | 2,325 / 1,499 | 2,370 / 1,974 | 0 / 0 |
| 80-85 | 259 / 256 | 15,803 / 16,073 | 923 / 1,294 | 1,912 / 2,087 | 20.7 / 21.1 |
| 85-90 | 252 / 249 | 14,265 / 14,690 | 863 / 901 | 1,763 / 1,874 | 0 / 0 |
| 90-115 (walk) | 241-255 / 249-266 | 2,330-12,250 / 1,136-12,410 | 466-884 / 0.6-537 | 579-1,685 / 123-1,617 | 0-0.3 |
| 115-140 (standing) | 267-272 / 268-273 | 276-291 / 1,000-1,630 | 0.4-0.7 | 57-145 | 0.0-0.7 |

The longest single wait of a second: up to 6.3 ms (lock1) and 9.6 ms (lock2). The phase table
over each run: allocate 116.5 / 90.5 us per call, of which lock wait 65.8 / 49.9 and clear 49.0 /
38.9 (the call timer of `sceKernelAllocateMainDirectMemory`, 50.6 us in lock1, starts after the
lock is taken, so it is the phase table less the lock wait). Frame pacing of the last 960 flips
(the standing part): 54.0 / 54.2 fps, p99 116.67 ms in both.

## Reading

- **The dip is not the memory lock.** In both runs the flips fall to 161-169 per 5 s at 65-75 s
  and come back to 249-262 at 75 s, while the lock's summed wait and hold stay as high or higher
  for the next 15 s (75-90 s: 863-2,325 ms of wait, 1,763-2,370 ms held per 5 s, with 249-262
  flips). Seconds 66-69 have the dip with 2-145 ms of wait each.
- **Who waits:** the streaming pool's workers (eight or more threads, 20-110 ms each per second at
  the peak). The main thread waited at most 88.9 ms in a 5 s bucket (under 2% of it), 37 us per
  call on average where it was listed.
- **S6 (the memset outside g_mem) is not supported by these numbers as a frame-rate fix.** It
  would shorten the workers' waits (clear is 32-37% of the time the timed calls hold the lock, by
  the `[memory]` lines; 40-45% of allocate's own time with its wait), not the dip. Kept as an
  optimization (docs/OPTIMIZATION-BACKLOG.md), not as the next step of the stall work.
- The whole load (65-115 s, about 108,400 allocations, 74,000 of them at 65-90 s; up to 7 GiB a
  second allocated in bursts) costs the flips 0-10% after 75 s; standing still, 216-330 calls a second remain, with no wait.

## Not judged, and next

- What the title does at 65-75 s that the next 15 s does not (the opens jump there, 7,000 files):
  a sampling run (`ariel-run --profile`, as `research/title-d-load-profile.md`) over the same
  route, the main and render threads' samples in those two buckets against 75-85 s.
- The steady holds of about one a second, seen in the menu too (the TODO's "~6.5 vblanks"): the
  same profile in the menu (no `[memory]` line there at all).
- Two runs only; the idle churn differs (221-291 against 1,000-1,630 allocations per 5 s standing).

## The same route with `--profile` (runs prof1, prof2, 2026-12-04)

Runs `run-20261204-prof1.*` and `-prof2.*`: the route script (`route-world-idle.pad`, 220 s,
exit 0 by `end`, dmesg empty in both, the same one not-supported line), ariel-run built from
the 2026-12-04 commit with `--profile` added to the run (the option combines with `--pad-script` as it is; no
change to ariel-run). Table made by `private/work/titleE/profwin.py` (local). The profile's
intervals are 50 watch ticks, about 5.5 s each (100 ms sleep plus the tick's work), so their
edges do not match the vblank buckets: the t column is the interval's end.

Flips per vblank 5 s bucket (the summary line), the dip in both: 60-65 s 240 / 248, 65-70 s
189 / 176, 70-75 s 166 / 161, then 247-270 / 252-270 to the end of the route.

| Interval ending (s) | flips | files opened | cores busy | read calls (rchar) MB | storage read MB | major faults | main thread CPU | streaming pool CPU (sum of 7) | `scePthreadMutexLock` time (calls) |
|---|---|---|---|---|---|---|---|---|---|
| 10-61 (menu) | 292-305 | 0-70 | 1.00-1.07 | 0.0-0.3 | 0 | 0-9 | 85-88% | 0-5% | under the top 10 |
| 66 / 66 | 218 / 222 | 4,521 / 4,490 | 2.50 / 2.35 | 39.2 / 39.0 | 0 | 3,982 / 4,131 | 86 / 84% | 134 / 120% | under the top 10 |
| 72 / 71 | 177 / 190 | 2,723 / 2,615 | 6.55 / 6.01 | 9.7 / 4.6 | 0 | 34,458 / 30,714 | 89 / 89% | 543 / 490% | **16.49 s (1.88 M) / 16.29 s (1.66 M)** |
| 77 / 77 | 285 / 273 | 55 / 192 | 6.03 / 6.48 | 1.6 / 4.0 | 0 | 17,896 / 22,787 | 83 / 82% | 468 / 513% | 5.52 s (1.55 M) / 5.64 s (1.77 M) |
| 83 / 82 | 285 / 281 | 4 / 3 | 7.93 / 7.47 | 0.1 / 0.2 | 0 / 0.4 | 18,969 / 17,054 | 77 / 78% | 623 / 581% | 4.94 s (1.63 M) / 4.91 s (1.49 M) |
| 88 / 88 | 283 / 279 | 63 / 62 | 7.64 / 7.66 | 0.1 / 0.1 | 0 / 0.6 | 16,639 / 16,856 | 81 / 80% | 579 / 578% | 3.34 s (1.58 M) / under the top 10 |
| 94 / 93 | 272 / 284 | 14 / 18 | 7.92 / 7.90 | 0.1 / 1.0 | 0 | 17,352 / 17,601 | 80 / 79% | 596 / 601% | 4.28 s (1.84 M) / 7.07 s (1.91 M) |
| 115-138 (standing) | 293-302 | 1-9 | 2.40-2.55 | 0.1-2.7 | 0 | 0-1 | 82-87% | 72-77% | under the top 10 |

(`scePthreadMutexLock` time is wall clock from call to return summed over all threads, so it
includes the wait for a held mutex; "under the top 10": the interval's ten largest were all
above it, mostly waits such as `scePthreadCondTimedwait`.)

The main thread's one sample per interval (its top frame):

| Part | prof1 | prof2 |
|---|---|---|
| menu, intervals ending 10-61 s | 9 of 10 at `__sched_yield` from `scePthreadYield` (title call site `eboot.bin+0x1119905`), 1 title code | 8 of 10 at the same yield site, 2 title code |
| dip, ending 66-72 s | title code (`libc.prx+0x818ac`), no sample | title code (`libc.prx+0x81832`; `eboot.bin+0x87f69e`) |
| after, ending 77-94 s | yield site once, three intervals with no sample (more than 4 threads ran) | yield site twice, two with no sample |
| walk and standing, ending 99-138 s | title code 5, yield 2, `ioctl` 1 | title code 6, yield 1, `ioctl` 1 |

## Reading of the profile runs

- **Not storage with a warm cache, not a full CPU.** `read_bytes` is 0 through the dip in both
  runs (the files come from the page cache: the board had been up about 12 h and had run the
  route before), and the dip starts in the interval with the least CPU of the load (2.35-2.50
  cores busy of 12 at 61-66 s, with 218-222 flips against 292-305 in the menu). In the
  intervals ending 77-99 s the process uses 6-8 cores with the flips back (3.7-4.7 at 104-110 s).
- **In both dip intervals, and not after: the files opened** (4,490-4,521 in the interval
  ending at 66 s, 2,615-2,723 in the next, then 0-192 per interval) with 44-49 MB of read calls
  over the two. This is the only figure of the table that marks the whole dip.
- **In the dip's second interval only: `scePthreadMutexLock`** at 16.3-16.5 s of summed time
  (8.8-9.8 us a call) against 3.3-7.1 s (2.1-3.7 us a call) in the intervals after, for about the
  same number of calls. In the first dip interval (ending at 66 s, 218-222 flips) it is under the
  table's tenth entry (5.53 / 5.66 s), so the mutex does not explain where the dip starts.
  Which mutexes, and which threads wait on them, the profile does not say (its function table
  is for all threads together).
- **Major faults are not storage.** Up to 34,458 major faults in an interval with 0 bytes read
  from the device: the board's kernel (Linux 6.18.62, `mm/memory.c:6406`, `mm_account_fault`)
  counts a retried fault (`FAULT_FLAG_TRIED`) as major. They rise with the load's churn and stay
  at 16,600-22,800 per interval after the dip with the flips back, so they do not mark the dip
  alone.
- **The main thread's CPU barely changes** (76-89% in every interval after the first, the menu
  included), but
  where it is does: in the menu and right after the dip it is sampled spinning in
  `scePthreadYield` (one title call site); in the dip and standing in the world it is sampled in
  title code. One sample per interval: 3 samples in the dip, so this is a lead, not a
  measurement.
- **The menu's spin.** In the menu the process is 1.0 core busy, with system time above user
  time (3.27-3.43 s against 2.17-2.64 s per interval) and `scePthreadYield` at 8.85-9.39 M calls
  per interval (2.5-3.8 M in the dip and right after it, 4.8-5.6 M standing in the world). The
  function table is for all threads together, so giving those yields to the main thread is an
  inference (it is the one thread busy in the menu, 85-88%, and 17 of its 20 menu samples are
  at the yield site): the main thread waits for something by yielding, not by blocking. At 54 fps in
  the menu (the ~1/s holds of the TODO), what it waits for is the next question.

## Not judged, and next

- Where the main thread's time goes, with enough samples to count: one sample per 5 s is
  too few. Next step: denser samples of the main thread alone under `--profile` (for example
  every 100 ms, the top frame counted per interval) and Ariel's call time split for the main
  thread, then the same route, two runs.
- The cold-cache case: a first load after a boot was not run (both runs had a warm page
  cache), so "not storage" holds for the warm case only; nor was it checked that `read_bytes`
  counts reads on the filesystem that holds the game.
- What the 7,000 opens cost and on which thread (the open path's time is not in the top 10 of
  any interval; the main thread's share of it is not known).
- What the main thread's yield loop at `eboot.bin+0x1119905` waits for (a flag written by
  another thread or by the GPU), in the menu: the ~1/s holds.
- The mutex time is summed over all threads; whether the main thread is among the waiters is
  not known.

## The main thread observed every 100 ms (runs main1, main2, 2026-12-05)

ariel-run at the 2026-12-05 commit: under `--profile` the watch thread now observes the title's main thread at
each 100 ms tick (50 observations per interval): its state, the innermost Ariel function it is
inside, and, when it is running, its place (title code as module+offset, a host function by its
symbol, then the nearest title address on the stack); a thread not running is not signalled.
Each interval also prints Ariel's function table for the main thread's own calls (the earlier
table sums every thread). Tests: `test_call_time` and `test_trap`, each with a control.

Runs `run-20261205-main1.*` and `-main2.*`: the same route script, 220 s, `--profile`, exit 0 by
`end` after 148 / 144 s (7,332 / 7,239 flips), the same one not-supported line. Kernel log: run
main2 empty; run main1 one line, the kernel's record of the deepest stack seen since boot for the
title's process (an information line; the board had booted about 50 min before; not seen in
main2, the same binary). Run main1 was the first title run after that boot: its first interval
read 316 MB from storage (`read_bytes`), main2's 0.

The dip, flips per profile interval: main1 160 and 154 (intervals ending 72 and 78 s), main2 196
and 182 (ending 66 and 72 s; 222 in the next); 294-305 in the menu before.

| Interval | flips | main thread at the yield site (of 50) | distinct places (of 50) | the main thread's own time in Ariel's functions | its `scePthreadMutexLock` |
|---|---|---|---|---|---|
| menu, ending 55-67 s | 294-305 | 37-40 | 9-13 | 4.80-4.93 s | 0.006-0.007 s (0.04 us a call) |
| dip, main1 72 / 78 | 160 / 154 | 16 / 16 | 28 / 26 | 3.20 / 2.46 s | 0.135 s (0.7 us a call) / under its top 10 |
| dip, main2 66 / 72 | 196 / 182 | 24 / 17 | 24 / 24 | 3.60 / 3.22 s | 0.153 s (0.7 us a call) / under its top 10 |
| after, ending 83-100 s | 249-283 | 0-13 | 30-41 | 2.14-2.93 s | 0.057-0.458 s |
| standing, ending 106-111 s | 277-294 | 21-24 | 21-27 | 2.95-3.16 s | 0.158-0.460 s |

(The yield site: `R in scePthreadYield, at __sched_yield < libc.prx+0x4f29`. Observations
blocked in a mutex (`S in scePthreadMutexLock`) are 0-2 of 50 in the dip intervals.)

## Reading of the main-thread runs

- **The main thread neither opens the dip's files nor waits on a mutex in it.** Its own
  `scePthreadMutexLock` is 0.135-0.153 s per dip interval (0.7 us a call) against 20.2 s summed
  over all threads in the same intervals (main1's ending at 72 s: 0.76 M calls, 26.7 us a call;
  main2's ending at 72 s: 1.53 M calls, 13.1 us a call): the mutex time is other threads'. In
  main1 that 20.2 s is in the dip's first interval, next to the 6,556 opens, so the earlier
  reading that the mutex time is not where the dip starts (prof1 / prof2) does not hold in every
  run: the intervals are not aligned with the dip the same way in each run. Its open, stat
  and read calls are under the tenth row of its table in every dip interval (the tenth is 0.033 s
  in main1's 72 s interval), so the opens (4,493-6,556 in the dip's first interval, 187-2,614 in its second) are other
  threads'.
- **In the dip the main thread yields less and runs more title code.** Its observations at the
  yield site fall from 37-40 of 50 in the menu to 16-24, and the places it is seen at spread from
  9-13 to 24-28 (title code, and `scePthreadGetspecific` / `scePthreadGetthreadid`, called 2.1-5.4 M
  times per interval against 0.3-0.5 M in the menu). Its CPU share does not change (86-89% in the dip, 82-87% in the menu): it
  is busy either way, and in the dip more of that time is the title's own work.
- **`scePadReadState` costs about 2 ms a call on the main thread, in every part of the route.**
  The [run] summary: 8,153 calls, 15.9 s, 1.95 ms on average, longest 138.1 ms (main1); 7,591
  calls, 15.6 s, 2.05 ms, longest 141.6 ms (main2): about 107 ms per second of run. With no
  controller attached (these runs are headless; the pad script injects the state) the SDK's pad
  (`sdk/src/pad.c` `drain`) looks for one again every `RESCAN_US` (1 s) inside the call, opening
  each `/dev/input/event*` (`scan`). Measured on the board after main2 (20 opens and closes each,
  `/proc/uptime`, 10 ms resolution): 15 ms per open and close for each of the two power buttons,
  30 ms for the video bus and for each of the two HDMI audio jacks, about 120 ms for the five.
  That is the size of the longest calls, and once a second it is the size of the menu's holds
  (~1/s, ~6.5 vblanks, about 108 ms). The holds' cause is not proven by this (the flips' timing
  was not compared with the scans'), and a run with a controller attached does not scan.
- An observation reads "no Ariel function" at an Ariel symbol (for example `at
  scePthreadGetspecific`) when the sample falls in that function's entry or exit, outside the
  ARIEL_CALL timer's scope; it is inside that function.

## Not judged, and next

- **Next step:** the rescan off the title's thread. On the PS5 the title's pad read does not look
  for devices (TO CHECK against the sources in that step's spec); a sketch: the scan on a system
  thread, the call reading the last state. First a check that the menu's ~1/s holds line up with
  the scans (the flips' times against the scan times), then the change with a test and a control,
  then the route, two runs.
- What the dip's title code on the main thread does (24-28 places, none above 6 of 50): denser
  samples would only split it further; the title's own work there is not Ariel's.
- What the yield loop at the menu waits for (`libc.prx+0x4f29` called from the title).
- Other titles were not rerun: the change touches every Ariel call (`process.h` ARIEL_CALL), but
  with `--profile` off it adds one load and compare per call and changes nothing the title sees;
  the full check passed. The off cost was not measured on the board, nor how much the 100 ms
  observations disturb the dip (main1's vblank buckets 152 / 202 / 150 against prof1's 240 / 189 /
  166; main1 was also the first run after a boot).
- The sampler's own limits: a thread that starts to wait between the state read and the signal
  can have a wait interrupted (SA_RESTART does not restart every call); a sample that times out
  (50 ms) can answer late as the next one.
- The board's open-and-close times were taken by a shell loop at 10 ms resolution and include the
  loop's own cost.
- The cold-cache world load: main1 read 316 MB from storage in its first interval but only
  1.7 / 0.9 MB in its dip, so the world's files were in the page cache already; a first world
  load with a cold cache was not run.
