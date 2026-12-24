# Phase 5, RADV comparison: the locked run, the alu control and the comparison

Part of [the Phase 5 comparison with RADV](../README.md).

## The locked run and the ALU control (2026-11-06)

**`20261106-144312-phase5-final` (the author, locked 1000 MHz, the session stopped): PASS 62/62.**
`calib` and `calib-after` within 1 % of R (-0.059 .. +0.037 %); every case judged before it
timed. **`compare.py` refused (exit 3), as designed: the ALU control failed.** Ariel 18,178.42 us,
RADV 18,198.02 us, +19.60 us (+0.108 %) against a tolerance of 13.80 us; the two distributions are
disjoint (Ariel max 18,190.6 us, RADV min 18,191.0 us). No other number of the run is read.

Why, three gfx-ok runs (clock auto, the sides interleaved, ratios read, not times):

1. `20261106-150605-phase5-alu-diag` (`tests/plans/radv-alu-diag.tests`): the difference is
   **proportional to the work**, about 0.1 % whether the work grows by iterations (+4.7 / +9.1 /
   +35 us at 1024 / 4096 / 16,384) or by workgroups (+5 / +9 / +44-49 us at 1024 / 4096 / 16,384).
   Not a fixed cost inside the interval, not a per-wave launch cost: the loop itself is slower.
   `RADV_DEBUG=shaders` (case `vk-shaders`): RADV's loop is Ariel's instruction for instruction,
   the registers moved (iterations in s4, the workgroup id in s7), and it starts at **byte 184** of
   the code (4 lines of 64 bytes); Ariel's `alu_aco.asb` loop starts at **byte 192** (aligned,
   3 lines). Both have one `s_nop` before the loop. The dispatch registers are equal except the
   initiator (RADV 0x2045 sets `FORCE_START_AT_000` and `TUNNEL_ENABLE`; Ariel 0x41).
2. `20261106-151047-phase5-alu-place` and `20261106-151402-phase5-alu-place`
   (`tests/plans/radv-alu-place.tests`): Ariel's own blob moved by `s_nop` at the entry
   (`asb_shift.py`, `alu_aco_nop{14,16,62}.asb`, checked in `make check`):

| Ariel blob | loop at byte | against the original, 4 pairs |
|---|---|---|
| `alu_aco_nop16.asb` (control: aligned again) | 256 | -0.04 .. 0.00 % (equal) |
| `alu_aco_nop14.asb` (184 mod 64, RADV's place in a line) | 248 | +0.41 .. +0.44 % |
| `alu_aco_nop62.asb` (184 mod 256) | 440 | +0.55 .. +0.58 % |
| RADV, `vkwork alu` | 184 (its own build) | +0.09 .. +0.11 % |

Established: **where the loop sits in memory changes this kernel's time by up to about 0.6 %**,
repeatably and in proportion to the work, and the aligned control sees no change. Not
established: why RADV's build lands at +0.1 %. Neither offset of RADV's loop reproduces it on
Ariel's side; RADV's code address on the board is not known (the drm-shim's `PGM_LO` is not the
board's), and the effect is not a simple function of the offset within a 64- or 256-byte block.
The control as approved (option 3: the same code, a difference above 3x the spread means the
harness measures differently) cannot pass while the code's placement differs by this much; how
to proceed is the author's decision (`TODO/part1-phases-0-5.md`).

## The comparison (2026-11-06, `20261106-144312-phase5-final`)

The ALU control after the author's decision (option A of the question above, `docs/DECISIONS.md`):
an ALU difference inside the code-placement band (0.58 %, the same loop moved in memory) does not
mean the harness differs. RADV's +0.108 % is inside it, so the table is read; a difference below
the band in a shader-bound quantity is not attributed to the driver (none of the rows below is
that close). `python3 tools/radv-compare/compare.py captures/20261106-144312-phase5-final/tests --md`, as it
printed:

[ok] ALU control: Ariel 18178.42 us, RADV 18198.02 us, difference +19.600 us (+0.108 %), tolerance 13.800 us: differs
[note] the ALU difference is inside the code-placement band (0.58 %, the same loop moved in memory): the harness is taken as equal; shader-bound differences below the band are not attributable
| quantity | side | rep a | rep b | spread | against Ariel (PS5 VS form) | tolerance | verdict |
|---|---|---|---|---|---|---|---|
| per draw, N = 4096 | Ariel (PS5 VS form) | 43.34 ns | 43.31 ns | 0.03 ns | (reference) | - | - |
| per draw, N = 4096 | Ariel (RADV's VS form) | 43.31 ns | 43.31 ns | 0.00 ns | -0.01 ns (-0.0 %) | 0.09 ns | equal within the tolerance |
| per draw, N = 4096 | RADV matched | 26.60 ns | 28.30 ns | 1.70 ns | -15.87 ns (-36.6 %) | 5.10 ns | differs |
| per draw, N = 4096 | RADV as shipped | 27.85 ns | 26.27 ns | 1.58 ns | -16.26 ns (-37.5 %) | 4.75 ns | differs |
| per draw, N = 16384 | Ariel (PS5 VS form) | 43.96 ns | 43.97 ns | 0.01 ns | (reference) | - | - |
| per draw, N = 16384 | Ariel (RADV's VS form) | 43.98 ns | 43.96 ns | 0.02 ns | 0.01 ns (+0.0 %) | 0.05 ns | equal within the tolerance |
| per draw, N = 16384 | RADV matched | 27.16 ns | 28.28 ns | 1.13 ns | -16.25 ns (-37.0 %) | 3.38 ns | differs |
| per draw, N = 16384 | RADV as shipped | 32.30 ns | 31.86 ns | 0.44 ns | -11.88 ns (-27.0 %) | 1.31 ns | differs |
| per layer, opaque | Ariel (PS5 VS form) | 84429.17 ns | 84426.67 ns | 2.50 ns | (reference) | - | - |
| per layer, opaque | RADV matched | 87095.00 ns | 87113.33 ns | 18.33 ns | 2676.25 ns (+3.2 %) | 55.00 ns | differs |
| per layer, opaque | RADV as shipped | 32006.67 ns | 32035.00 ns | 28.33 ns | -52407.08 ns (-62.1 %) | 85.00 ns | differs |
| per layer, max | Ariel (PS5 VS form) | 214431.67 ns | 214180.00 ns | 251.67 ns | (reference) | - | - |
| per layer, max | RADV matched | 252736.67 ns | 253053.33 ns | 316.67 ns | 38589.17 ns (+18.0 %) | 950.00 ns | differs |
| per layer, max | RADV as shipped | 32005.83 ns | 31990.83 ns | 15.00 ns | -182307.50 ns (-85.1 %) | 755.00 ns | differs |
| alu (control) | Ariel (PS5 VS form) | 18176.12 us | 18180.72 us | 4.60 us | (reference) | - | - |
| alu (control) | RADV matched | 18197.36 us | 18198.68 us | 1.32 us | 19.60 us (+0.1 %) | 13.80 us | differs |

What each row says, and what is not established:

1. **Per draw: RADV pays 37 % less** (matched 26.6-28.3 ns against Ariel's 43.3-44.0 ns; as
   shipped 26.3-32.3 ns). The VS form is not the reason: Ariel with RADV's VS form is equal to
   Ariel's own within 0.09 ns. The packets (step 2b, `radv_ref/cu_*`): RADV's draw is 10 dwords
   (two user SGPRs and `DRAW_INDEX_2`); Ariel's is 15, because `ariel_cmd_draw_index()` rewrites
   `VGT_PRIMITIVE_TYPE` (uconfig) and `VGT_GS_OUT_PRIM_TYPE` (a context register) before every draw
   with unchanged values. **Not established** which of the two costs the 16 ns; the test is the
   Phase 4 follow-up (the draw without the redundant writes, judged and timed), and removing them
   is an SDK change (a proposal).
2. **Per layer, matched (both linear, no DCC): Ariel is faster**, by 3.2 % opaque and 18.0 % with
   MAX. The recorded differences: RADV's blend word for MAX has no separate alpha (`CB_BLEND0_CONTROL`
   0x40000161, the same result in every channel, step 2a); its clear is a draw. **Not established**
   which one costs, or whether anything else does.
3. **Per layer, as shipped: 32.0 us per layer, opaque and MAX alike** (64.8 px per clock at
   1000 MHz, against Ariel's 24.6 opaque and 9.7 MAX on its linear target): -62 % and -85 %. This
   is the optimal tiling (`64KB_R_X`) with DCC, and **every layer is one flat color**, the best
   case for DCC. **Not established** how much is the tiling and how much DCC's compression of
   flat blocks: a layer with varying colors is the test that separates them (`TODO/part1-phases-0-5.md`).
4. The floors (one draw, one layer) are not judged against each other (option 3): the clears
   differ by construction.

For the SDK: the per-draw cost and the color target's layout are the two places where the
driver does better than Ariel today, both recorded in `docs/PS5-ALIGNMENT.md`; each needs its own
proposal before the SDK changes (rule 4).
