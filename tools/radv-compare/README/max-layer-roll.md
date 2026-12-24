# Phase 5, RADV comparison: the max layer and the context roll

Part of [the Phase 5 comparison with RADV](../README.md).

## The MAX layer and the context roll (follow-up, 2026-11-06)

The instrument, the SDK unchanged: `tests/perf/overdraw --layer-sep none|break|ctx|ctx2|prim|nobin`
writes, before every layer after the first: nothing; `EVENT_WRITE BREAK_BATCH` (`VGT_EVENT_TYPE`
14, Mesa `gfx10.json`); `VGT_GS_OUT_PRIM_TYPE` again (context); `PA_SC_CLIPRECT_RULE` again (another
context register, the default state's value); `VGT_PRIMITIVE_TYPE` again (uconfig); or, for `nobin`,
nothing between layers and the binner off for the frame (`PA_SC_BINNER_CNTL_0` 0x10040123, RADV's
GFX10 disabled value, `radv_get_disabled_binning_state()`). No pixel changes (every frame judged).

The gfx-ok smokes (`20261106-181602-phase5-layersep`, `20261106-181947-phase5-layersep`, PASS
24/24 and 36/36; auto clock, **not judged**, the a / b repeats agreeing): per MAX layer none
162.1 / 162.6 us, break 162.4 / 163.4, **ctx 138.3 / 138.4, ctx2 138.3 / 138.5**, prim 161.9 / 162.5,
nobin 173.9 / 162.5; opaque none 42.5, ctx 42.5, **nobin 36.8**. So far: **any context register
written between overlapping MAX layers makes each ~15 % cheaper**; closing the binner's batch does
not, nor does turning the binner off. The binner hypothesis above is not supported. Why a context
roll speeds blending up is not established. Separately, the binner off made the opaque layer ~13 %
cheaper. The locked plan `tests/plans/radv-layersep-1000.tests` (the author) gives the numbers.

**Locked** (`20261106-212719-phase5-layersep-1000`, 38/38, 1000 MHz, calib +0.015 .. +0.068 % of R;
per layer, repeats a / b, the largest spread 0.64 us):

| Between layers | MAX | opaque |
|---|---|---|
| nothing (the SDK) | 237.10 / 237.21 us | 84.43 / 84.47 us |
| `BREAK_BATCH` | 237.41 / 238.04 | - |
| `VGT_GS_OUT_PRIM_TYPE` again (context) | **214.58 / 214.40** | 84.41 / 84.45 |
| `PA_SC_CLIPRECT_RULE` again (context) | **214.16 / 214.45** | - |
| `VGT_PRIMITIVE_TYPE` again (uconfig) | 237.50 / 237.69 | - |
| nothing, RADV's binner off for the frame | 236.38 / 236.26 | **73.13 / 73.16** |

So: a context register written between overlapping MAX layers, any register, gives back the 214 us
of Phase 4 (-9.6 %); the old SDK's per-draw `VGT_GS_OUT_PRIM_TYPE` was such a write. The binner is
not the cause (closing its batch or turning it off changes nothing for MAX). The mechanism is
**not established**. The opaque layer does not care about the context roll, but is 13 % cheaper
with the binner off.

**The PS5's binner setting.** The SDK's default state took RADV's `PA_SC_BINNER_CNTL_0`
(0x19FC01B0, `BINNING_ALLOWED`); the PS5's register defaults (`sceAgcGetRegisterDefaults2`, level 3,
Kyty `Graphics.cpp` `g_cx_reg_info1` entry 57) set 0x00000002: `BINNING_MODE` 2 =
`DISABLE_BINNING_USE_NEW_SC` (Mesa `gfx10.json`), while RADV's disabled value is mode 3, the legacy
scan converter. `--layer-sep newsc` (the PS5's value for the frame) and `newsc-ctx` (with the
context write too), gfx-ok smoke `20261106-214525-phase5-binner` (auto clock, **not judged**, 40/40,
every frame judged), per layer a / b:

| | MAX | opaque |
|---|---|---|
| none | 163.79 / 161.49 us | 42.46 / 42.44 us |
| ctx | 139.99 / 136.81 | 42.49 / 42.49 |
| RADV's binner off | 163.96 / 163.64 | 36.82 / 36.81 |
| **the PS5's binner setting** | 165.45 / 164.89 | **33.48 / 33.52** |
| the PS5's and ctx | **139.37 / 139.28** | 33.51 / 33.55 |

The PS5's setting makes the opaque layer 21 % cheaper (RADV's disabled form 13 %), leaves MAX
alone, and the context write's gain adds on top.

**Locked** (`20261106-235329-phase5-binner-1000`, 42/42, calib within 0.06 % of R, a / b):

| | MAX | opaque |
|---|---|---|
| none (the SDK) | 237.66 / 237.83 us | 84.44 / 84.44 us |
| ctx | 214.97 / 215.47 | 84.44 / 84.43 |
| RADV's binner off | 236.00 / 236.01 | 73.16 / 73.15 |
| **the PS5's binner setting** | 240.60 / 240.14 (+1.1 %) | **66.56 / 66.56 (-21.2 %)** |
| the PS5's and ctx | 216.22 / 215.60 | 66.56 / 66.54 |

The opaque gain is confirmed; the PS5's setting costs the MAX layer 1.1 % (2.7 us, beyond the
1.4 us tolerance), nothing in the smoke's resolution. The fix is `sdk/PROPOSAL-binner.md`, approved
and implemented 2026-11-07: the default state writes the PS5's word; `--layer-sep nobin / newsc`
stay as the instrument (`newsc` now equals the default). Every drawing plan ran again gfx-ok (seven
runs, all PASS): the color images bit for bit as before; `cube-ht`'s raw HTILE depth bytes differ
(the compressed encoding follows the rasterization order), its depth values judged equal.

### What the context roll really does (follow-up, 2026-11-06, evening)

Six gfx-ok smokes (auto clock, every frame judged, repeats a / b agreeing unless said) and two direct
runs on the board took the mechanism apart with new instruments on `tests/perf/overdraw`: `--layer-ts`
(a bottom-of-pipe timestamp after every layer: the completion profile inside a frame), `--sep-every N`,
`--throttle K` (a `WAIT_REG_MEM` on layer i-K's fence before layer i: the CP held with no context
roll), `--pending-ib`, `--in-flight 1|3`, `--fill` (how the target is cleared) and the flush
separators `cbflush | cbwb | gl2wb | gl2inv`. Per layer in us at auto clock; "profile" is the p50
completion interval of layers 1..63 of a 64-layer frame.

1. **The roll is not the mechanism; holding the CP is** (`20261106-223959-phase5-roll`,
   `20261106-224946-phase5-throttle`). The profile without a roll: layers 1-3 at 139, then 162 for
   the rest. With a roll before every layer: 138 for layers 1..56, then `154 131 162 162 162 162 162`:
   the last seven layers slow, with the 130 us CP DMA fill of the next frame (8 MB at 64 GB/s)
   showing in the `154 131`. A roll every N layers gives 138.6 (N 2), 138.8 (3), 143.6 (4), 149 (6),
   155.4 (8), 162.8 (12), 163.6 (16): exactly the layers drawn after the CP, held up to seven
   contexts ahead, has left the frame. `--throttle K` with **no context write at all** gives 137.2-137.8
   for K 2..16 (K 1: 150, the pipe drains between layers). The timestamps cost nothing (none-ts =
   none, ctx-ts = ctx).
2. **What the hold changes is when the CP executes the next frame's IB start.** That start carries
   two GL2 invalidates, executed by the CP at once: the kernel's per-job `ACQUIRE_MEM`
   (`gfx_v10_0_emit_mem_sync()`, GCR GL2 WB+INV, GL1 / GLV / GLK / GLM INV) and the ring's
   (`ariel_ring_begin()`, the same GCR), then the top timestamp and the CP DMA fill. Without a roll
   the CP reaches them during layer 3; with rolls, seven layers before the end. With `--fill none`
   (no DMA at all) the transition is still at layer 3 (`20261106-232311-phase5-flush`): the fill is
   not the cause. **A GL2 invalidate between every layer makes every layer 180-182** (`gl2inv`, in
   any structure); **a GL2 write-back does not** (`gl2wb`: 163-165 with one frame in flight, the
   write-back's own cost). So a GL2 invalidate leaves the CB's read-modify-write slower for the rest
   of the frame; why the effect persists past the first layer is **not established**.
3. **The fast rate (138) exists only in the two-frames-in-flight structure.** With one frame in
   flight every layer is 160-162 whatever is done: rolls, the throttle, a CB flush
   (`CACHE_FLUSH_AND_INV_TS`), the fence's event with the GL2 write-back, a draw clear followed by
   any of them (`20261106-224946`, `-232311`, `-233019-phase5-cbwb`). With three in flight, or
   with an empty IB queued behind each frame (`--pending-ib`), the layers are slow too
   (`20261106-230014-phase5-pending`; with three in flight the CP entered the next IB before the
   previous frame's end in only 143 of 299 frames, cause not established). The fast state has
   appeared only when a frame's layers followed the previous frame's fence (CB flush and invalidate,
   GL2 write-back) **and** the next IB's GL2 invalidate had executed before that fence. No
   single-frame sequence reproduced it: **not established**. Ruled out: the GPU clocks the SMU
   reports (socclk 1254, uclk 450, constant; `gpu_metrics` sampled at 2 ms in both states), the CPU
   keeping the fabric busy (eight cores spinning: 161-164 in every case), the fill DMA's bandwidth
   (130 us, one layer), the binner, the context count.
4. **How the target is cleared sets the whole frame's MAX rate** (`20261106-231452-phase5-fill`,
   `-233019`): CP DMA through L2 (the SDK's `ariel_cmd_fill()`, DMA_DATA DST_ADDR using L2, LRU)
   160-162; **a full-screen opaque draw 174** (and still 174 after a CB flush, the fence's event or a
   GL2 write-back); CP DMA with `DST_CACHE_POLICY` Stream slower still (slope 190 / 174 for one /
   two in flight); a GL2 write-back right after the DMA changes nothing. **The opaque layer does not
   care about any of it**: 42.44-42.52 for DMA, DMA + write-back and the draw clear; nor about the
   roll, the hold or the invalidate (earlier smokes).
5. **Consequence for the comparison.** The MAX "regression" (214 -> 237 us locked) is not a cost of
   the primitive state or of the bare draw: the old per-draw context writes held the CP, so the next
   frame's GL2 invalidates landed seven layers before the end instead of at layer 3, and the slope
   measured mostly fast layers. Measured with one frame in flight, the old draw (`ctx`) and the new
   (`none`) give the same layer: 160-162 (profiles). The MAX per-layer number of this workload is a
   property of the frame structure (two frames on one target, the CP's lead, the IB start's
   invalidates) as much as of the driver; RADV's `vkwork overdraw` has its own structure (its own
   flushes at submission), so the MAX rows of the comparison compare structures too. The robust
   MAX metric is `--in-flight 1 --layer-ts` and the median of the completion intervals: with one
   frame in flight the slope `(P(64) - P(16)) / 48` is contaminated by a frame gap that grows with
   the frame (0.05 ms after 16 layers, 0.8 ms after 64; the CPU spins on the fence, so not a sleep;
   cause not established).

The per-draw rows are unaffected: the cubes are opaque with depth, and the opaque layer showed none
of these effects. What stays open is in `TODO/part1-phases-0-5.md`; the SDK proposal (`sdk/PROPOSAL-binner.md`) keeps
the binner change and drops any "fix" for the MAX layer.
