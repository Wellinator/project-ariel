# Phase 5, RADV comparison: where the draw cost goes

Part of [the Phase 5 comparison with RADV](../README.md).

## Where the draw cost goes (follow-up, 2026-11-06)

Ariel's draw costs 43-44 ns against RADV's 27-28 ns. The packets differ in two registers that
`ariel_cmd_draw_index()` rewrites before every draw with unchanged values: `VGT_PRIMITIVE_TYPE`
(uconfig) and `VGT_GS_OUT_PRIM_TYPE` (a context register). RADV writes a tracked context register
only when its value changes and marks each such write as a context roll (level 1: Mesa 26.2.6
`src/amd/common/ac_cmdbuf.h` `ac_cmdbuf_opt_set_ctx_reg()`; `ac_gather_context_rolls.c` is Mesa's
tool for finding them as bottlenecks). The PS5's AGC keeps both registers in a primitive-state
object built once (`sceAgcCreatePrimState`: `VGT_SHADER_STAGES_EN`, `VGT_GS_OUT_PRIM_TYPE`,
`GE_CNTL`, `GE_USER_VGPR_EN`, `VGT_PRIMITIVE_TYPE`) and set with the register-set calls, while its
draw call emits the draw alone (level 3: Kyty `Graphics.cpp` `GraphicsCreatePrimState`,
`GraphicsDcbDrawIndexAuto`).

The instrument, the SDK unchanged: `tests/perf/cubes --draw-regs both|prim|gsout|none` (`--mode draws`)
writes, in draws 2..N, only the named registers before `DRAW_INDEX_2`, in the SDK's own encoding;
`both` is the same bytes as the default (the control), `none` is RADV's draw. The gfx-ok smoke
(`20261106-155255-phase5-drawregs`, PASS 24/24: every mode judged, one draw = N draws bit for bit)
is **not readable**: on the auto clock the control failed (`both` 17-21 ns against the default's
43 at 4096 cubes; the default 17 ns at 16,384 against 44 locked), the clock changing state between
cases as in Phase 4. The numbers come from the locked plan `tests/plans/radv-drawregs-1000.tests` (the
author).

**The locked run (`20261106-161649-phase5-drawregs-1000`, the author, 1000 MHz, the session stopped):
PASS 26/26**, calib -0.067 .. +0.037 % of R; every mode judged before it timed. Per draw =
(P(draws) - P(inst)) / N, the p50 bottom-to-bottom periods, reps a / b:

| draws 2..N write | N = 4096 | N = 16,384 |
|---|---|---|
| both registers (the SDK's default) | 43.31 / 43.29 ns | 43.96 / 43.97 ns |
| both, rewritten by the instrument (the control) | 43.29 / 43.30 | 43.98 / 43.98 |
| `VGT_PRIMITIVE_TYPE` only | 37.47 / 37.40 | 38.09 / 38.09 |
| `VGT_GS_OUT_PRIM_TYPE` only | 27.61 / 27.58 | 28.23 / 28.25 |
| none (RADV's draw) | **21.75 / 21.69** | **22.35 / 22.34** |

The control equals the default (-0.00 / +0.01 ns against 3x the repeat spread, 0.06 / 0.04 ns).
**The larger cost is `VGT_PRIMITIVE_TYPE` (uconfig), about 15.7 ns per write; the context register
`VGT_GS_OUT_PRIM_TYPE` costs about 5.9 ns**; the two add up to the whole difference (21.6 ns). Why the
uconfig write costs that much is not established. Without both, Ariel's draw (21.7-22.3 ns) is
faster than RADV's (26.6-28.3 ns in the comparison, whose period equalled its CPU time: an upper
bound). RADV and radeonsi write `VGT_PRIMITIVE_TYPE` only when the topology changes (Mesa
`radv_cmd_buffer.c`, `si_state_draw.cpp`); the fix is `sdk/PROPOSAL-prim-state.md`.

**The fix (`sdk/PROPOSAL-prim-state.md`, approved and implemented 2026-11-06):** the AGC-style
primitive state, set once after the VS; the draws emit the draw alone (9 dwords for a cube of
`--mode draws`: the start instance and `DRAW_INDEX_2`; RADV's 10). CPU: `draw_ib_test` keeps every
RADV comparison at 0 unexpected and checks the five registers, the bare draw and the refusals
(no VS, no primitive state, the other VS stage, after `CLEAR_STATE`), each with a control. Board,
gfx-ok, every image judged with the new SDK: `20261106-164125-phase3` (200 cases),
`20261106-165145-phase4-inst`, `20261106-165228-phase4-cubes`, `20261106-165330-phase4-overdraw`,
`20261106-165415-phase4-vsab`, `20261106-165502-phase7` (the launcher's UI renderer) and the
instrument's smoke `20261106-165530-phase5-drawregs`: all PASS. The new per-draw number comes from
the locked `tests/plans/radv-drawregs-1000.tests` again (now `none` must equal the default, about
22 ns, and `both` keep the old 43-44 ns) and the per-draw rows of `tests/plans/radv-final.tests`.

**Measured after the fix, locked (the author):**

`20261106-170545-phase5-drawregs-1000` (PASS 26/26, calib -0.050 .. +0.080 % of R): per draw, the
SDK **21.75 / 22.33 ns** (N = 4096 / 16,384), was 43.3 / 44.0; the control `none` (the same bytes)
equal to the default (-0.01 ns against 0.06; +0.01 against 0.01, at the tolerance); `both` (the old
draw) 43.3 / 44.0 again, `prim` 37.4 / 38.1, `gsout` 27.6 / 28.2 as before. CPU per cube 13.0 ns
(was 17.4).

`20261106-172058-phase5-final` (PASS 62/62, calib +0.017 .. +0.082 % of R), `compare.py --md` as it
printed:

[ok] ALU control: Ariel 18189.72 us, RADV 18208.86 us, difference +19.140 us (+0.105 %), tolerance 12.360 us: differs
[note] the ALU difference is inside the code-placement band (0.58 %, the same loop moved in memory): the harness is taken as equal; shader-bound differences below the band are not attributable
| quantity | side | rep a | rep b | spread | against Ariel (PS5 VS form) | tolerance | verdict |
|---|---|---|---|---|---|---|---|
| per draw, N = 4096 | Ariel (PS5 VS form) | 21.72 ns | 21.77 ns | 0.05 ns | (reference) | - | - |
| per draw, N = 4096 | Ariel (RADV's VS form) | 21.76 ns | 21.71 ns | 0.05 ns | -0.01 ns (-0.0 %) | 0.15 ns | equal within the tolerance |
| per draw, N = 4096 | RADV matched | 27.08 ns | 26.39 ns | 0.69 ns | 4.99 ns (+23.0 %) | 2.08 ns | differs |
| per draw, N = 4096 | RADV as shipped | 28.20 ns | 26.69 ns | 1.51 ns | 5.70 ns (+26.2 %) | 4.54 ns | differs |
| per draw, N = 16384 | Ariel (PS5 VS form) | 22.34 ns | 22.34 ns | 0.01 ns | (reference) | - | - |
| per draw, N = 16384 | Ariel (RADV's VS form) | 22.35 ns | 22.35 ns | 0.00 ns | 0.01 ns (+0.0 %) | 0.02 ns | equal within the tolerance |
| per draw, N = 16384 | RADV matched | 26.67 ns | 28.67 ns | 2.01 ns | 5.33 ns (+23.9 %) | 6.02 ns | equal within the tolerance |
| per draw, N = 16384 | RADV as shipped | 31.84 ns | 32.89 ns | 1.04 ns | 10.02 ns (+44.9 %) | 3.13 ns | differs |
| per layer, opaque | Ariel (PS5 VS form) | 84487.50 ns | 84453.33 ns | 34.17 ns | (reference) | - | - |
| per layer, opaque | RADV matched | 87115.00 ns | 87119.17 ns | 4.17 ns | 2646.67 ns (+3.1 %) | 102.50 ns | differs |
| per layer, opaque | RADV as shipped | 32022.50 ns | 32028.33 ns | 5.83 ns | -52445.00 ns (-62.1 %) | 102.50 ns | differs |
| per layer, max | Ariel (PS5 VS form) | 237256.67 ns | 238278.33 ns | 1021.67 ns | (reference) | - | - |
| per layer, max | RADV matched | 252531.67 ns | 253350.00 ns | 818.33 ns | 15173.33 ns (+6.4 %) | 3065.00 ns | differs |
| per layer, max | RADV as shipped | 32016.67 ns | 32042.50 ns | 25.83 ns | -205737.92 ns (-86.5 %) | 3065.00 ns | differs |
| alu (control) | Ariel (PS5 VS form) | 18190.40 us | 18189.04 us | 1.36 us | (reference) | - | - |
| alu (control) | RADV matched | 18210.92 us | 18206.80 us | 4.12 us | 19.14 us (+0.1 %) | 12.36 us | differs |

- **Per draw, Ariel is now ahead of RADV**: 21.7-22.3 ns against RADV matched 26.4-28.7 (+23 %;
  at 16,384 "equal within the tolerance" only because RADV's own repeats spread 2.0 ns) and as
  shipped 26.7-32.9 (+26 / +45 %). The VS form still changes nothing.
- **A regression, not predicted: the MAX layer is ~11 % slower** (237.3 / 238.3 us per layer, was
  214.4 / 214.2 in `20261106-144312-phase5-final` and Phase 4); the frame of 64 MAX layers went
  from 13,877.6 to 15,173.5 us (p50), while RADV's in the same runs did not move (16,262.1 /
  16,254.3 us) and Ariel's opaque layer did not either (84.4 / 84.5 us). The only change between the
  runs is the per-draw register writes the SDK no longer emits. **Hypothesis, not established**:
  the primitive binner. On GFX10 RADV runs it with one context state per bin
  (`radv_get_binning_settings()`: `context_states_per_bin = 1`, "Using higher settings on GFX10+
  can cause random GPU hangs"), and both drivers break the batch on a PS or `CB_TARGET_MASK` change
  (`BREAK_BATCH`, `radv_cmd_buffer.c`, `si_state.c`). If a context register write closes the batch,
  the old per-draw `VGT_GS_OUT_PRIM_TYPE` gave every layer its own batch, and now consecutive
  full-screen layers share one; RADV, which writes no context register between layers either, has
  the slowest MAX layer of the three. The test that tells: the overdraw with a `BREAK_BATCH` event
  (or the old context write) between layers; predicted, if the hypothesis holds, back to ~214 us.
