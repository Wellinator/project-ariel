# Phase 5: the Phase 4 workloads through Vulkan on the board's RADV

The plan: `sdk/PROPOSAL-radv-compare.md` (approved 2026-11-06). Ariel's numbers are Phase 4's
(`tests/perf/README/workloads.md`); here the same three workloads run through Vulkan on the board's own RADV
(Terra's Mesa 26.2.4), and each number is compared with Ariel's in the same run. The SDK does
not change.

- [The program and the three workloads](README/workloads.md): `vkwork`, step 1 (the ALU control), steps 2a and 2b (overdraw, instanced cubes), step 3 (the comparison table and the closing plan).
- [The locked run, the ALU control and the comparison](README/locked-run.md): the locked run and the ALU control (code-placement band), the comparison of `20261106-144312-phase5-final`.
- [Where the draw cost goes](README/draw-cost.md): the follow-up on where the per-draw cost goes (draw registers, run 20261106-161649).
- [The MAX layer and the context roll](README/max-layer-roll.md): the follow-up on the MAX layer, the binner hypothesis, and what the context roll really does.
- [The comparison with the binner off](README/binner-off.md): the 2026-11-07 comparison with the binner off (`20261107-112115-phase5-final`).
