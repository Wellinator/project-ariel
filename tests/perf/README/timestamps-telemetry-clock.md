# Phase 4: GPU timestamps, telemetry, the thermal cutoff and the owned clock

Part of the Phase 4 measurements: [index](../README.md).

## GPU timestamps: RADV's two forms (`sdk/PROPOSAL-telemetry.md` 1A, CPU, 2026-11-06)

`ariel_cmd_write_timestamp(cb, va, ARIEL_TS_TOP_OF_PIPE / ARIEL_TS_BOTTOM_OF_PIPE)`
(`sdk/include/ariel/cmdbuf.h`) writes the 64-bit GPU counter in the two forms of RADV's
`radv_write_timestamp()` (Mesa 26.2.6 `radv_query.c`): at the top of the pipe a `COPY_DATA`
from the counter (`SRC_SEL` 9) to memory with `COUNT_SEL` and `WR_CONFIRM`, written when the CP
reaches it; at the bottom a `RELEASE_MEM` `BOTTOM_OF_PIPE_TS` with `INT_SEL` 3 (send data after
write confirm), `DATA_SEL` 3 (the counter), no GCR, cache policy LRU. No flush is added, as RADV
adds none unless barrier bits are pending. `ariel_gpu_ticks_to_ns()` (`device.h`) converts with
`gpu_counter_freq`, split so `ticks * 1e6` cannot overflow.

The reference: `tools/radv_draw_ref --timestamps` (`make timestamp`), the NGG passthrough
triangle with `vkCmdWriteTimestamp2` at `TOP_OF_PIPE` first and `BOTTOM_OF_PIPE` after the
rendering, query pool reset on the host so no reset packets land in the IB. RADV emitted no
flush before either packet. Its words: `c0044000 00110509 0 0 lo hi` and
`c0064900 00000528 63000000 lo hi 0 0 0`.

`ts_ib_test` (in `make check`) walks RADV's main IB, takes the one counter `COPY_DATA` and the
one `BOTTOM_OF_PIPE_TS` timestamp `RELEASE_MEM`, records the SDK's call at their addresses:
**6/6 and 8/8 dwords equal**. Controls, each seen: the older `ariel_cmd_timestamp()` (the frame
fence's form, cache policy bypass and `INT_SEL` 0) differs in dwords 1 and 2; the event changed
to `CACHE_FLUSH_AND_INV_TS` differs in 1 dword; the copy without `COUNT_SEL` in 1 dword. A
4-byte-aligned address and an overflow are refused; the tick conversion matches values by hand,
including 2^44 ticks at 100 MHz, where `ticks * 1e6` would overflow.

### On the board: both forms around one dispatch (`20261106-102423-phase4-ts`, PASS 4/4)

`alu_test --ts both` (`tests/perf/ts_pair.h`, `tests/plans/perf-ts.tests`, gfx-ok, governor `auto`)
nests both forms in one repetition: `f0` flushed, `top`, the dispatch, `bottom`,
`CS_PARTIAL_FLUSH`, `f1` flushed. Judged: results bit-exact and every repetition's order (all
four written, top < bottom <= f1, f0 < f1; exit 4; the rule checked in `alu_selftest` with
four controls, each seen). 0 repetitions out of order in 500. Reported (p50; the values step by
40 ns):

| Case | bottom - top | f1 - f0 - (bottom - top) | ratio | top - f0 | f1 - bottom |
|---|---|---|---|---|---|
| `ts-nd` (no dispatch, control) | 1.16 us | -0.44 us | 1.61 | -0.84 us | 0.40 us |
| `ts-one` (1 x 1) | 1.72 us | +0.04 us | 0.980 | -0.84 us | 0.88 us |
| `ts-small` (96 x 256) | 35.96 us | 0.00 us | 1.000 | -0.88 us | 0.92 us |
| `ts-full` (4096 x 4096) | 9174.32 us | 0.00 us | 1.000000 | -2.64 us | 2.60 us |

What it means:

- **The two forms give the same interval** for any dispatch that is not empty: the difference
  is 0.00 us p50 (min -0.60, max +0.28 us in `ts-full`), the ratio 1.000 to 6 digits there.
  The flushing form does not add its L2 write-back to the interval: it **shifts both ends**.
  Its start `f0` retires 0.84-2.64 us after the CP has already reached `top` (the CP does not
  wait at a `RELEASE_MEM`), and its end `f1` retires 0.40-2.60 us after `bottom`; the two
  delays are equal within 0.04-0.08 us when the dispatch writes as much as the fill before it.
- **The delays grow with the dirty bytes** (observed, not isolated): about 0.4 us with almost
  nothing to write back (`ts-nd`'s end), 0.84-0.92 us after the 70-90 KiB fill of the small
  cases, 2.6 us around the 1.06 MiB fill and the kernel's 1 MiB output in `ts-full`. Two sizes
  are not a law; a sweep of the output size would make it one.
- **The ratio cancels the clock state:** in both runs one `ts-full` repetition ran in the
  1000 MHz state (18178-18183 us against 9172-9176 us), and its ratio stayed within 0.000065
  of 1. The comparison needs no lock.
- **For Phase 5 and the workloads:** RADV's form is the one to use (the same packets RADV and
  titles emit, no hidden flush); the flushing form's numbers so far equal it for these
  dispatches. `ts-nd`'s 1.16 us is the floor of RADV's form here: the CP's own time from
  `top` to an empty bottom-of-pipe event.

## Telemetry, the frame CSV and the thermal cutoff (`sdk/PROPOSAL-telemetry.md` 3 and 4A, 2026-11-06)

Harness code, not SDK API (a PS5 title reads no sensors):

- `telemetry.h`: a thread sampling at 10 Hz hwmon `temp1_input` (edge, m°C) and
  `power1_average` (PPT, µW), and `gpu_metrics` v2.2 `temperature_gfx` / `_soc` (centi-°C) and
  `throttle_status` (the header must read 128 / 2 / 2, else the file is refused). A missing or
  refused source is reported at open and written `NA`, never 0. **No clock column**: no sensor
  reads the clock on this board. The CSV: `t_ns,temp_edge_mC,temp_gfx_cC,temp_soc_cC,ppt_uW,throttle`.
- The cutoff: the sampling thread trips when the edge reaches the limit (85 °C for workloads);
  the workload polls `tele_tripped()` and exits 7. A cutoff without the edge sensor is refused.
- `frame_csv.h`: one row per frame (`frame,cpu_begin_ns,cpu_submit_ns,gpu_begin_ns,gpu_end_ns,flip_ns`,
  an empty `flip_ns` without a flip) and the summary: frame time (flip to flip, else CPU begin
  to CPU begin), GPU time, CPU time, each p50 / p99 / max, by `alu_test`'s percentile rule
  (index `round(p (n - 1))`), plus the clock state and the maximum edge temperature.

CPU (`tele_test`, in `make check`, a fake sysfs folder): the values written by hand come back;
controls, each seen: `power1_average` removed (reported, `NA` in the CSV), `gpu_metrics`
content revision 1 (refused), a 45 °C limit with the edge at 51 °C (trips in under 1 ms of
the start: the first sample), p99 of 101 samples with one outlier (the common value; with two,
the outlier); the 85 °C limit at 51 °C does not trip in 0.5 s, the edge raised to 85.000 °C
does; frame / GPU / CPU statistics by hand.

Board (`tests/plans/perf-tele.tests`, gfx-ok; `tele_run`): run `20261106-095027-phase4-tele` PASS
4/4 but **`power1_average` read 0 in the first sample of each process** (1/50, 1/1, 1/20).
Isolated over ssh: a `power1_average` read right after a `gpu_metrics` read returns 0 (8 of 8
in the order temp, `gpu_metrics`, power), never with 5 ms or more between them or without the
`gpu_metrics` read; `tele_open()`'s probe reads `gpu_metrics` just before the first sample. The
cause in the driver is not looked at. Fixed by a 20 ms wait after the probe (the thread's own
samples are 100 ms apart), and `tele_run` now fails on any PPT of 0. Run
`20261106-095328-phase4-tele` **PASS 4/4**: all 3 sources on `card1`, 0 zero PPT samples in
50 + 1 + 20; idle edge 50-51 °C, `temperature_gfx` 50.0-51.0 °C, PPT 51.2-57.4 W, throttle 0;
the 30 °C control tripped at the first sample (0.3 ms, limit 200 ms) with exit 7; 85 °C at idle
did not trip in 2 s. The CSV is in the capture (`tests/tele-sample.csv`; the runner now gives
each test `ARIEL_TESTS_DIR`).

## The clock owned by the system (`sdk/PROPOSAL-telemetry.md`, approved 2026-11-06)

`tools/remote/ariel-clock.sh lock MHZ | restore | status` (root): sets the governor's
frequency `min = max = MHZ` in `/etc/oberon-config.yaml`, never the voltage lines, only inside
the range the file already has, and refuses anything above its ceiling (1000 MHz unless
`--assisted`: the author's limit, 2000 MHz being the BC-250 Control Center's "Extreme"). The
configuration from before the first lock is saved outside the deployed tree
(`/var/lib/ariel-clock/`) and restored byte for byte. A plan with `#!clock MHZ` has the runner
lock before its first case and restore in its exit handler (failure and Ctrl-C included); a
plan cannot grant itself `--assisted`. The report's header says whether the clock was locked.

CPU (`tools/remote/ariel-clock-test.sh`, in `ariel-dev`): a copy of the board's 98-byte file;
lock 1000 gives the expected bytes, restore gives the original, 2000 refused without
`--assisted`, a second lock keeps the first saved file, out-of-range and malformed files
refused untouched: **0 failures, 1/1 control** (a copy of the script that also rewrites the
voltage lines is refused). The first version of the control locked at 1000, which the voltage
lines already read, so the mutation changed nothing: the control was not seen, and now locks
at 1500.

Board, before any lock (2026-11-06): `/etc/oberon-config.yaml` sha256 `4fac53f3...58e6`, 98 B,
`root:root 644`, `oberon-governor` active.

### The first locked run: R at 1000 MHz (`20261106-093255-phase4-clock`, PASS 3/3)

The author ran `tests/plans/perf-clock.tests` (`#!clock 1000`). `clock-status` showed the range in
effect `1000 1000` and the saved configuration `1000 2000`, the governor active. The ALU kernel
(`alu_aco.asb`, split, 4096 x 4096, 60 repetitions), bit-exact in every repetition:

| Case | min (us) | p50 (us) | max (us) |
|---|---|---|---|
| `calib-ref` | 18177.5 | **18181.4** | 18186.8 |
| `calib-again` | 18176.0 | 18182.0 | 18189.1 |

**R = 18181.4 us**, the first case's p50. Every repetition of both cases lies within -0.03 % /
+0.04 % of R (judged by hand from the two logs this time). R equals the `auto` slow state's
18.18 ms (`20261104-190522-phase4-alu`), so that state is the governor's 1000 MHz. Power over
the 5 s `gpu_metrics` window (the kernel's 1.1 s plus idle, not isolated): PPT 53.6-86.9 W
instantaneous (mean 63.4), `power1_average` 57.8-75.3 W; the 56-58 W expected from the 2026-11-04
50 ms samples is in that range but not separated from the idle part of the window. Edge
temperature 50-54 C. After the run, over ssh without sudo: the yaml sha256 `4fac53f3...58e6`,
98 B, `root:root 644`, `oberon-governor` active, `/var/lib/ariel-clock/` empty.

**The rule from now on** (`tests/perf/calib.h`): `alu_test --expect-us 18181.4 --tolerance 1` fails
with exit 6 when any repetition lies outside 1 % of R. Tolerance: the two cases spread 0.07 %
in all, so 1 % is about 14 times that; the fast state (about R / 2) is -50 %. Checked in
`make check` (`alu_selftest`): the two locked runs' extremes are inside; control: one
fast-state repetition (9175.5 us, `20261106-081357`) among locked ones is caught; the
boundary by hand (990.0 and 1010.0 us inside of R = 1000, 989.9 and 1010.1 outside). The plan
now judges with it (`calib`) and has a board control: the same kernel against R / 2 =
9090.7 us must exit 6 (`calib-control`).

### The judged plan (`20261106-101851-phase4-clock`, PASS 3/3)

The author ran the plan again, now judging. `clock-status`: `1000 1000` in effect, `1000 2000`
saved, the governor active. `calib` (60 repetitions, bit-exact): min / p50 / max 18176.3 /
18180.4 / 18185.7 us, **0 of 60 outside 1 % of R** (-0.028 % .. +0.024 %), exit 0.
`calib-control` (10 repetitions judged against R / 2 = 9090.7 us): 18176.7 / 18180.2 /
18181.8 us, **10 of 10 outside** (+99.95 % .. +100.01 %), exit 6 as required: the rule sees a
wrong state. Three locked runs of the same kernel now lie within -0.03 % / +0.04 % of R. After
the run, over ssh without sudo: the yaml sha256 `4fac53f3...58e6`, 98 B, `root:root 644`,
`oberon-governor` active, `/var/lib/ariel-clock/` empty.
