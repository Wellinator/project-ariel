# Phase 5, RADV comparison: the comparison with the binner off

Part of [the Phase 5 comparison with RADV](../README.md).

## The comparison with the binner off (2026-11-07, `20261107-112115-phase5-final`)

The closing plan again after `sdk/PROPOSAL-binner.md` (the SDK writes `PA_SC_BINNER_CNTL_0` 0x2,
the PS5's register default) and with the robust MAX row (`ariel-od-max1-64-{a,b}`: one frame in
flight, `--layer-ts`, the p50 of consecutive layers' completion intervals). PASS 64/64, every
frame judged; calib 0 of 30 / 0 of 60 repetitions outside 1 % of R (-0.054 .. +0.029 %). The smoke
before it: `20261107-111024-phase5-final-smoke` (64/64, auto, not judged; the new row 165.6 /
163.9 us). `compare.py --md` as it printed:

[ok] ALU control: Ariel 18181.18 us, RADV 18198.72 us, difference +17.540 us (+0.096 %), tolerance 1.920 us: differs
[note] the ALU difference is inside the code-placement band (0.58 %, the same loop moved in memory): the harness is taken as equal; shader-bound differences below the band are not attributable
| quantity | side | rep a | rep b | spread | against Ariel (PS5 VS form) | tolerance | verdict |
|---|---|---|---|---|---|---|---|
| per draw, N = 4096 | Ariel (PS5 VS form) | 21.75 ns | 21.72 ns | 0.03 ns | (reference) | - | - |
| per draw, N = 4096 | Ariel (RADV's VS form) | 21.75 ns | 21.73 ns | 0.02 ns | 0.00 ns (+0.0 %) | 0.09 ns | equal within the tolerance |
| per draw, N = 4096 | RADV matched | 27.36 ns | 27.09 ns | 0.27 ns | 5.49 ns (+25.3 %) | 0.82 ns | differs |
| per draw, N = 4096 | RADV as shipped | 26.85 ns | 28.73 ns | 1.88 ns | 6.05 ns (+27.9 %) | 5.65 ns | differs |
| per draw, N = 16384 | Ariel (PS5 VS form) | 22.33 ns | 22.32 ns | 0.01 ns | (reference) | - | - |
| per draw, N = 16384 | Ariel (RADV's VS form) | 22.35 ns | 22.34 ns | 0.01 ns | 0.02 ns (+0.1 %) | 0.04 ns | equal within the tolerance |
| per draw, N = 16384 | RADV matched | 27.88 ns | 27.65 ns | 0.23 ns | 5.44 ns (+24.4 %) | 0.69 ns | differs |
| per draw, N = 16384 | RADV as shipped | 31.47 ns | 31.62 ns | 0.15 ns | 9.22 ns (+41.3 %) | 0.45 ns | differs |
| per layer, opaque | Ariel (PS5 VS form) | 66545.83 ns | 66537.50 ns | 8.33 ns | (reference) | - | - |
| per layer, opaque | RADV matched | 87096.67 ns | 87085.00 ns | 11.67 ns | 20549.17 ns (+30.9 %) | 35.00 ns | differs |
| per layer, opaque | RADV as shipped | 31984.17 ns | 32026.67 ns | 42.50 ns | -34536.25 ns (-51.9 %) | 127.50 ns | differs |
| per layer, max | Ariel (PS5 VS form) | 240955.00 ns | 241760.00 ns | 805.00 ns | (reference) | - | - |
| per layer, max | RADV matched | 253579.17 ns | 253529.17 ns | 50.00 ns | 12196.67 ns (+5.1 %) | 2415.00 ns | differs |
| per layer, max | RADV as shipped | 32050.00 ns | 32017.50 ns | 32.50 ns | -209323.75 ns (-86.7 %) | 2415.00 ns | differs |
| per layer, max, one frame in flight | Ariel (PS5 VS form) | 241640.00 ns | 241720.00 ns | 80.00 ns | (reference) | - | - |
| alu (control) | Ariel (PS5 VS form) | 18181.44 us | 18180.92 us | 0.52 us | (reference) | - | - |
| alu (control) | RADV matched | 18198.40 us | 18199.04 us | 0.64 us | 17.54 us (+0.1 %) | 1.92 us | differs |

- **The draw is unchanged**: 21.7 / 22.3 ns, RADV matched +24-25 %, as shipped +28 / +41 %; the
  VS form still changes nothing.
- **The opaque layer is 21 % cheaper**: 66.5 us, was 84.5 (`20261106-172058-phase5-final`), as the
  binner plan predicted (66.56, `20261106-235329-phase5-binner-1000`). RADV matched, whose binner
  setting did not change, is now **+30.9 %** behind Ariel (was +3.1 %); RADV as shipped (optimal
  tiling + DCC, flat colors) is still 2.08 times faster (32.0 us).
- **The MAX layer**: the two-in-flight slope 241.0 / 241.8 us (was 237.3 / 238.3 with the binner
  on, +1.4 %; the binner plan measured +1.1 %), and **the robust row 241.6 / 241.7 us** with an
  80 ns spread: the same rate (the difference 0.3 us is inside 3 x the slope's 0.8 us spread). The
  locked profile is flat: every layer 239-244 us, layers 15-63 at 241-242. So at 1000 MHz with
  the binner off the two-in-flight structure no longer measures a faster state; the auto smokes'
  138 us state (with a context roll) was not tried here. RADV matched's MAX layer (253.6 us,
  +5.1 %) is measured with its own frame structure (see "What the context roll really does",
  point 5) and has no one-in-flight row.
- What these rows do not judge: why RADV matched's opaque layer is 31 % behind (its own binner
  settings, clears and flushes: the cause is not isolated), and the as-shipped column's DCC with
  flat colors (a layer of varying colors is the open follow-up in `TODO/part1-phases-0-5.md`).
