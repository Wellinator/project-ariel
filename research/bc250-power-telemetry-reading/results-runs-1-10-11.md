# S6: runs 1, 10 and 11 (2026-11-29, ArielOS; the 2026-11-28 commit deployed, for run 11 again the one of 2026-11-29)

Part of `research/bc250-power-telemetry-reading.md` (at its 500-line limit). Run after run 0
passed (amendment 4, C6), one at a time, each judged before the next; the board answered
`ariel status` after each, every case passed, the kernel log held only the set-* cases' 9
`Unsupported clock type` lines.

## Run 1, the reads' cost (GPU idle): PASS

`20261129-011450-perf-smuread`, `smuclk_judge.py --run1`: every read ret 0, 256 burst + 64
spaced (20 ms) per file and point.

| Point | File | Answer (every read) | tb - ta burst min / median / max | spaced min / median / max |
|---|---|---|---|---|
| 1000 | freq (0x37) | 0x000003e8 (1000) | 14.63 / 14.71 / 372.44 us | 41.12 / 44.48 / 352.47 us |
| 1000 | query (0x0F) | 0x000003e8 (1000) | 18.00 / 23.19 / 375.48 us | 41.36 / 44.41 / 346.18 us |
| 2000 | freq | 0x000007d0 (2000) | 14.63 / 14.71 / 363.08 us | 40.93 / 44.47 / 366.58 us |
| 2000 | query | 0x000007d0 (2000) | 16.45 / 20.59 / 401.14 us | 40.63 / 41.34 / 360.95 us |

At idle both files answer the set clock exactly; this does not tell the request from the clock
(both are the same at idle; sections 4-7 decide that). Reported for section 4 and K1, decided
there before run 8: the shortest read 14.63 us, below the 24.4 us a 4096-read window needs; the
median read 20.02 us, plus 2 w (51.6 us) 71.6 us, against K1's 500 us.

## Run 10, pm_metrics at idle: every judged part has its class

`20261129-011523-perf-smuread`, `pm_judge.py`: 347 reads accepted, pmfw_version 0x00580600. I1
HOLDS (200 pairs, 0 mismatches; control fails 200), I2 HOLDS (400 / 0; control fails 400), W
CONFIRMED (9 at 66.000 W or more, 189 at 64.255 W or less, 2 between), R-c pass, the window H2
(GROWS; its unit, the slope of dur against G, 25003 per ms), the mid-read windows inside the
plain 50 ms group. R-a / R-b need run 11.

## Run 11, pm_metrics under load: FAIL (data), no class given

`20261129-011601-perf-smuread`, judged with run 10. The load ran (pairs under load 460 at 1000,
220 at 2000; windows 259.7 / 131.1 ms; clock points 1014.1 / 2008.8 MHz) and I1 / I2 still hold,
but amendment 2 B3's bracket check fails in 39 of 40 repetitions: the offset intervals
`[t_a - 10 r0, t_b - 10 r0]` before and after a dispatch do not overlap; the after interval's
midpoint lies 541-577 us (1000, one repetition 958 us) / 251-376 us (2000) later, with no trend
across repetitions; the offset itself moves by that much each repetition. Repetition 11 at
2000 is the one that passes.

The cause, measured (a line fitted through every bracket's midpoint and `r0`, not a rule of the
judge): over 6.03 s (1000) and 3.12 s (2000), **`s_memrealtime` advances at 99.8135 / 99.8143
MHz against CLOCK_MONOTONIC (-1865 / -1857 ppm)**, the same at both clocks; the line's largest
residual is 379 us (1000, one wide bracket of 0.85 ms) and 109 us (2000). B3 assumed the
counter at 100.000 MHz exactly ("10 ns/tick"), so from the before bracket to the after one
(299.5 ms at 1000, 154.4 ms at 2000) the offset moves 0.56 / 0.29 ms, beyond most brackets'
widths (35-850 us, medians 79 / 67 us). With the fitted rate (`o = t - r / f_fit`) 0 of 40
repetitions fail to overlap at either clock (the review's recomputation).

Which of the two is off was not known then (amendment 6 since: the GPU's, GPU OFF): the 100 MHz is the GPU's nominal reference
(AMDGPU_INFO_TIMESTAMP, `clksw_common.h`); CLOCK_MONOTONIC follows the kernel's TSC calibration.
A third clock (the PC's, over the network, minutes apart) tells them apart. Until then, every
MHz figure derived as `100 MHz x q` (S3, S3b, S4, run 0's sensor) carries this 0.19 %
uncertainty in scale, and so does every time converted to seconds at 10 ns/tick (S4's step and
ramp times); only ratios (the clock under load against the light clock, one time against
another in the same domain) are free of it.

Next (an amendment before run 11 again): B3 with the rate fitted from the run's own brackets
(offsets `t - r / f_fit`), the residual bound stated, and the third clock's check. Written as
[amendment-5.md](amendment-5.md) (the rate from the opening brackets, the closing ones test it);
this run is not judged by it (D5).

## Run 11 again, judged by amendment 5: every judged part has its class

`20261129-155145-perf-smuread` (the 2026-11-29 commit deployed; the board rebooted before, so
`20261129-155119-perf-smuread` set 1000 first: `pre-clk` median 10.1580, the 1000 level),
judged with run 10 (`pm_judge.py`, exit 0). Every case passed; the kernel log held only the
set-* cases' 9 lines each.

| Case | Pairs under load / outside | Windows (ms) | Brackets' widths (ms) | Clock point | f_fit (opening residual) |
|---|---|---|---|---|---|
| pm-pairs-load-1000 | 460 / 60 | 259.7-262.7 | 0.037-0.126 (median 0.079) | 1014.1 MHz | 99.8138 MHz (21.1 us) |
| pm-pairs-load-2000 | 221 / 45 | 131.1-131.9 | 0.036-0.797 (median 0.075) | 2009.0 MHz | 99.8158 MHz (325.8 us) |

Every repetition's brackets overlap with `f_fit`; every repetition holds pairs under load.
Classes with run 10: I1 HOLDS (986 pairs, 0 mismatches; control fails 985), I2 HOLDS (1972 / 0;
control fails 1968), W CONFIRMED (775 at 66.000 W or more, 209 at 64.255 W or less, 2 between),
**R-a pass** (`Current.Power[1]` under load 90541-91955 mW at 2000 against 48716-49433 mW at
1000), **R-b pass** (1000 under load against idle 24512-47283 mW), **R-c pass** (0 fetches with
Power[0] + Power[1] above the socket's), rails **SANE**; the window H2 as run 10. These are the
firmware's own figures, not checked against a meter. The clock points are `100 MHz x q`
(nominal; about 0.186 % lower in real time, amendment 6).
