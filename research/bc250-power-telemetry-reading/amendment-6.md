# S6, amendment 6: the third clock (2026-11-29, before its samples)

Part of `research/bc250-power-telemetry-reading.md` (amendments 1-5 in this folder). Run 11
measured `s_memrealtime` at 99.8135 / 99.8143 MHz against the board's CLOCK_MONOTONIC
(`results-runs-1-10-11.md`); amendment 5 D4 left open which of the two is off. Written before
any sample of the check below. No rule of the design or of amendments 1-5 changes.

## E1. A fact found first (no run)

The board's kernel log (ArielOS, `dmesg` of the boot of 2026-11-29): `tsc: Detected 3193.932 MHz
processor`, then `tsc: Refined TSC clocksource calibration: 3194.034 MHz`; the clocksource is
`tsc` (`/sys/devices/system/clocksource/clocksource0/current_clocksource`). 3194.034 / 32 =
99.8136 MHz, run 11's ratio (99.8136 MHz from the opening brackets at 1000, amendment 5 D5). So
the TSC and `s_memrealtime` are consistent with one reference, a nominal 3200 / 100 MHz pair,
that the kernel's calibration (against the PIT / HPET, `arch/x86/kernel/tsc.c`) finds 0.186 %
slow. That the two share a reference is inferred from the ratio, not from a source. Either the
reference really runs 0.186 % below nominal (then `s_memrealtime` is 99.81 MHz real and
MONOTONIC is right), or the calibration is off by that much (then MONOTONIC runs fast).

## E2. The check: the board's MONOTONIC against the dev PC

`tests/perf/clock_third.py --sample 31 --interval 30 --out FILE` on the dev PC: per sample the
PC's `time.time_ns()` before and after one ssh command that prints the board's boot_id and
`/proc/uptime` (CLOCK_BOOTTIME: CLOCK_MONOTONIC plus suspended time, `fs/proc/uptime.c`; the
board does not suspend; 10 ms resolution). No GPU access. 31 samples, 30 s apart (15 min).

- x (ppm): the least-squares line `uptime = a + (1 + x 1e-6) t_pc` through (the PC's midpoint,
  uptime) over every sample.
- Hypotheses: x = 0 (**GPU OFF**: MONOTONIC keeps the PC's time, `s_memrealtime` is about
  99.81 MHz real) and x = 1e6 (1 / 0.998135 - 1) = +1868.5 ppm (**MONOTONIC OFF**:
  `s_memrealtime` is 100.000 MHz real, MONOTONIC runs fast). A verdict when |x - h| < 934 - M
  for one of them (934 ppm: half the distance), M = 3 x the largest |residual| / the span (the
  fit's own margin); else NOT DECIDED.
- Data checks (FAIL): at least 10 samples, span at least 300 s, the same boot_id throughout,
  every ssh command exit 0, every round trip below 2 s.
- Selftest (`make -C tests/perf check`): both hypotheses, the opposite sign, the half-way point,
  each data check, a 0.5 s residual that pushes M past the gap.

## E3. What the check assumes (not proven)

The PC's clock is off by less than 934 - M ppm over the 15 minutes. The PC runs Windows' time
service (`w32tm /query /status` at 2026-11-29: last successful sync 12:03 local, source
time.windows.com, leap indicator 3 "not synchronized" at the time of the query), so between
syncs it runs on its crystal and the service's last frequency correction. No source here bounds
that crystal; a PC clock 934 ppm off would drift 3.4 s an hour, which the service's syncs would
show. The board has no NTP process (`ps`: init, mdev, udhcpc, dropbear, ariel_launcher), so
nothing steers its MONOTONIC rate during the check.

## E5. The result (2026-11-29, about 15:30-15:45 UTC on the board)

`private/power/s6-third-clock/20261129-samples.json`, `clock_third.py --judge`: 31 samples,
span 899.9 s, round trip min / median / max 172.1 / 207.6 / 493.8 ms, one boot_id, every ssh
exit 0. **x = -137.4 ppm**, largest residual 81.0 ms, M = 270.1 ppm: |x| < 934 - 270.1 = 663.9,
**verdict GPU OFF**. The -137 ppm itself (the PC against the board, either side) is not judged.

## E4. What follows

GPU OFF: every MHz figure `100 MHz x q` (S3, S3b, S4, run 0's sensor) is 0.186 % high in real
time and every tick-to-seconds conversion at 10 ns 0.186 % short; ratios are unchanged. Written
in BOARD-FACTS and the power model. MONOTONIC OFF: those figures stand, and the CPU's time
(every `t_*` in ns) is 0.187 % fast. NOT DECIDED: a longer run (an hour) before any conclusion.
