# Proposal: blending (after NGG) (2026-11-05)

Status: **approved 2026-11-05: option A**, the five points at the end as recommended (a bare
"prossiga", after the author asked which path serves the PS5 and the final goal best). The text
below is the one revised after the board probe ("Board probe"): the SX word is read on this board,
so the recommendation had changed from "RADV's two words" to "the PS5's one word, with the default
state's SX at 0". Three additions were agreed with the approval:

1. **Board condition** (as for NGG): the whole `tests/plans/graphics.tests` on the new default state must
   give, for every draw without blending, the `[hash]` CRCs of run `20261105-133125-phase3`
   (blending off with SX 0 is radeonsi's state on this chip, not yet a run of ours). If it fails:
   option B, with no API change. **Met (2026-11-05, run `20261105-163749-phase3`):** 33 of 33
   `[hash]` CRCs equal (`tools/hash_cmp.py`), the whole plan 137/137; option B is not needed.
2. A CPU check that the SDK's packets have the forms Kyty saw in PS5 command buffers
   (0xC0016900 at offset 0x1E0 + slot, 0xC0046900 at 0x105, `CB_TARGET_MASK` alone).
3. A board case with the PS5's default word, `CB_BLEND0_CONTROL` 0x20010001 (off, separate alpha
   set): it must draw as blending off. Every converted title starts from it. **Done on the board**
   (`blend-ps5-default`, run `20261105-163749-phase3`): it draws as blending off.

Implemented on the CPU the same day (`sdk/include/ariel/draw.h`, `sdk/src/draw.c`,
`tests/graphics/draw_ib_test` section 10). Changes from the text below, found while implementing:

- `ariel_blend_control_init()` gives the word 0 (the default state's value: off, fields ZERO /
  ADD / ZERO), not "ONE / ZERO". The equation fields stay in the word while `ENABLE` is 0, as
  given, so the PS5's default word is expressible (ONE / ZERO, separate alpha ONE / ZERO, off =
  0x20010001: checked).
- `struct ariel_blend_control` has a second member, `alpha_eq`: the alpha equation as given, put
  into the word only while separate alpha is on (either call order gives the same word).
- The `alpha` preset is compared on RADV's NGG configuration and on the default blob; not on the
  legacy VS (there is no legacy blend reference, and the blend state does not depend on the
  vertex stage).
- Every comparison of `draw_ib_test` now requires the eight `SX_MRTn_BLEND_OPT` registers written
  0 by the SDK, whatever RADV has, and counts 8 expected differences per draw.
- The board test (`tests/graphics/tri_blend_test.c`, ready, not run): two backgrounds by iteration (the
  probe's), not four quadrants; the tolerance is per channel (0 where the expected value is exact
  in UNORM8); each control is judged against the model of the planted state; addition 3 is the
  `ps5-default` preset; the condition of addition 1 is judged by `tools/hash_cmp.py`.

## What is needed

The launcher draws text and UI over a background: a pixel shader's color mixed with what the
target already holds, by its alpha. Every title needs the same. The step ends with a board test
in which a translucent triangle over a known background gives, per pixel, the blend the CPU
reference computes, in the scanout's B8G8R8A8 format too.

## Facts from the sources (Mesa 26.2.6 in `ariel-mesa`; reference = RADV on the gfx1013 drm-shim)

New references (`make -C tools/radv_draw_ref blend`, `tests/graphics/radv_ref/blend_*`): the NGG
passthrough triangle (`RADV_DEBUG=nonggc`, the SDK's RADV configuration) with one Vulkan blend
state per preset (`radv_draw_ref.c`, `k_blend`: blend constants 0.25, 0.5, 0.75, 1.0), each
compared with the same draw without blending (`ngg_tri_nonggc`, `ngg_tri_bgra_nonggc`) by
`reg_diff.py`.

| Fact | Source |
|---|---|
| **Blending changes 6 registers and nothing else** (no packet, no flush, the same 11 other packets): `CB_BLEND0_CONTROL` (0x28780), `SX_MRT0_BLEND_OPT` (0x28760), and `CB_BLEND_RED` .. `CB_BLEND_ALPHA` (0x28414 .. 0x28420, one 4-register write). Same set for every preset and for the B8G8R8A8 target | `blend_*_diff.txt` |
| The pixel shader and its export are unchanged: `SPI_SHADER_COL_FORMAT` stays `FP16_ABGR`, `CB_SHADER_MASK` 0xF. For `COLOR_8_8_8_8` UNORM the normal and the blend export formats are the same (`FP16_ABGR`); other formats differ (UNORM16 blends through 32-bit exports, R8 UNORM without RB+ uses `32_R`): not in this step | `ac_shader_util.c` `ac_choose_spi_color_formats()`; the diffs |
| `CB_COLOR0_INFO` does not change with blending: `BLEND_CLAMP` is already set for UNORM (the SDK's color target writes it, `draw.c`) | the diffs; `ac_descriptors.c` (`S_028C70_BLEND_CLAMP`) |
| `CB_COLOR_CONTROL` stays 0x00CC0010 (`MODE CB_NORMAL`, `ROP3 COPY`); logic ops and dual source are other paths | `radv_cmd_buffer.c` `radv_emit_cb_render_state()` |
| `CB_BLENDn_CONTROL` fields: `COLOR_SRCBLEND` [4:0], `COLOR_COMB_FCN` [7:5], `COLOR_DESTBLEND` [12:8], `ALPHA_SRCBLEND` [20:16], `ALPHA_COMB_FCN` [23:21], `ALPHA_DESTBLEND` [28:24], `SEPARATE_ALPHA_BLEND` 29, `ENABLE` 30, `DISABLE_ROP3` 31. Factors (`BlendOp`): ZERO 0, ONE 1, SRC_COLOR 2, ONE_MINUS_SRC_COLOR 3, SRC_ALPHA 4, ONE_MINUS_SRC_ALPHA 5, DST_ALPHA 6, ONE_MINUS_DST_ALPHA 7, DST_COLOR 8, ONE_MINUS_DST_COLOR 9, SRC_ALPHA_SATURATE 10, CONSTANT_COLOR 13, ONE_MINUS_CONSTANT_COLOR 14, CONSTANT_ALPHA 19, ONE_MINUS_CONSTANT_ALPHA 20 (dual source 15..18, `BOTH_*` 11, 12: not in this step). Functions (`CombFunc`): DST_PLUS_SRC 0, SRC_MINUS_DST 1, MIN_DST_SRC 2, MAX_DST_SRC 3, DST_MINUS_SRC 4 | `gfx10.json`; `radv_pipeline_graphics.h` `radv_translate_blend_factor()` (the `_GFX6` constant codes below GFX11), `radv_translate_blend_function()` |
| RADV sets `SEPARATE_ALPHA_BLEND` and the three alpha fields **only** when the alpha equation differs from the color one; otherwise the alpha fields stay 0 and the hardware uses the color equation for alpha (premultiplied: 0x40000501) | `radv_translate_blend_equation()`; `blend_premul_diff.txt` |
| RADV rewrites the equation in two ways before encoding: MIN / MAX force both factors to ONE (`radv_normalize_blend_factor()`), and `func(src * DST, dst * 0)` becomes `func(src * 0, dst * SRC)` with subtractions reversed (`radv_blend_remove_dst()`, "blending optimizations for RB+", same result). Seen in `blend_revsub`: the alpha equation `SUBTRACT(src * DST_ALPHA, dst * 0)` was encoded as `DST_MINUS_SRC(src * 0, dst * SRC_ALPHA)` | `radv_pipeline_graphics.c`; `blend_revsub_diff.txt` |
| **`SX_MRTn_BLEND_OPT` is an RB+ hint.** RADV computes it from the same equation (per factor `BLEND_OPT_PRESERVE_*_IGNORE_*`, per function `OPT_COMB_*`; tables `radv_translate_blend_opt_factor()` / `_function()`, then two interdependency rules) and writes it whenever the chip **has** RB+ registers (`has_rbplus`: GFX9 and later). Blending off: `OPT_COMB_BLEND_DISABLED` (6) in both halves = 0x06000600, the value the SDK's default state already writes | `radv_emit_cb_render_state()`; `ac_gpu_info.c` (`has_rbplus = ... gfx_level >= GFX9`) |
| **RB+ is not allowed on gfx1013**: `rbplus_allowed` is true only for some APUs, VEGA12 and GFX10_3 and later. RADV therefore sets `DB_SHADER_CONTROL.DUAL_QUAD_DISABLE` and skips the other RB+ state (`SX_PS_DOWNCONVERT`, `SX_BLEND_OPT_EPSILON`, `SX_BLEND_OPT_CONTROL`: absent from the IBs). Whether the SX reads `SX_MRT0_BLEND_OPT` at all with RB+ off is **not documented** in the sources; the board probe below shows that it does | `ac_gpu_info.c` (`rbplus_allowed`); `radv_cmd_buffer.c` (`S_02880C_DUAL_QUAD_DISABLE(has_rbplus && !rbplus_allowed)`, `radv_emit_rbplus_state()` asserts `rbplus_allowed`) |
| **radeonsi never writes `SX_MRTn_BLEND_OPT` on this chip**: its write is inside `if (rbplus_allowed)`, so the register keeps the kernel's clear-state value, **0** (`OPT_COMB_NONE`), while radeonsi blends | `gallium/drivers/radeonsi/si_state.c` (`si_create_blend_state_mode()`, the only `R_028760_SX_MRT0_BLEND_OPT` write); `tests/graphics/kernel/clearstate_gfx10.h` (`SX_MRT0..7_BLEND_OPT` 0) |
| Blend constants are written only when blending is on for some target (`RADV_DYNAMIC_BLEND_CONSTANTS` dropped otherwise), even when no factor uses them (`blend_add`) | `radv_pipeline_graphics.c` (`!radv_pipeline_is_blend_enabled() -> states &= ~RADV_DYNAMIC_BLEND_CONSTANTS`), `radv_emit_blend_constants_state()` |
| The write mask is `CB_TARGET_MASK` (4 bits per target; `TARGET0_ENABLE` = R, G, B, A). Mask 0x3: only `CB_TARGET_MASK` changes as state; RADV also drops the unused color components from the linked pixel shader (fewer user SGPRs), which the SDK does not do (stages compiled alone). Mask 0: RADV also sets `CB_COLOR_CONTROL.MODE CB_DISABLE`, `CB_SHADER_MASK` 0, `SPI_SHADER_COL_FORMAT` ZERO and a larger bin size | `blend_mask3_diff.txt`, `blend_mask0_diff.txt`; `radv_emit_cb_render_state()` (`MODE(CB_NORMAL)` only `if (color_att_count > 0 && color_write_mask)`) |
| No `BREAK_BATCH` event on a `CB_TARGET_MASK` change on GFX10: RADV emits it only with more than one context state per bin, and GFX10 uses 1 ("higher settings on GFX10+ can cause random GPU hangs") | `radv_emit_cb_render_state()`; `radv_physical_device.c` `radv_get_binning_settings()` |
| A comment in the SDK was wrong: `draw.c` called 0x06000600 "`OPT_COMB_NONE`"; field value 6 is `OPT_COMB_BLEND_DISABLED` (`OPT_COMB_NONE` is 0). The value was right; the comment is corrected with this proposal (no code change) | `gfx10.json` `SX_OPT_COMB_FCN`; `sdk/src/draw.c` |

The values RADV encodes (the preset's Vulkan state, then the two words):

| Preset | Color | Alpha | `CB_BLEND0_CONTROL` | `SX_MRT0_BLEND_OPT` |
|---|---|---|---|---|
| `alpha` (text, UI) | SRC_ALPHA, ONE_MINUS_SRC_ALPHA, ADD | ONE, ONE_MINUS_SRC_ALPHA, ADD | 0x65010504 | 0x01510154 |
| `premul` | ONE, ONE_MINUS_SRC_ALPHA, ADD | the same | 0x40000501 | 0x01510151 |
| `add` | ONE, ONE, ADD | the same | 0x40000101 | 0x01110111 |
| `minmax` | MAX | MIN | 0x61410161 | 0x03110411 |
| `const` | CONSTANT_COLOR, ONE_MINUS_CONSTANT_ALPHA | CONSTANT_ALPHA, ONE_MINUS_CONSTANT_COLOR | 0x6e13140d | 0x01770177 |
| `srcsat` | SRC_ALPHA_SATURATE, ONE | ONE, ZERO | 0x6001010a | 0x01010176 |
| `revsub` | DST_COLOR, SRC_COLOR, REVERSE_SUBTRACT | DST_ALPHA, ZERO, SUBTRACT (rewritten) | 0x64800288 | 0x05400577 |
| `alpha` on B8G8R8A8 | as `alpha` | | 0x65010504 | 0x01510154 (the format does not enter) |

PS5 side. Level 2 (public descriptions of GNM, **not verified**): blending is a small state object
per render target slot, `Gnm::BlendControl` (`init()`, `setBlendEnable()`,
`setColorEquation(srcMultiplier, func, dstMultiplier)`, `setAlphaEquation(...)`,
`setSeparateAlphaEnable()`), bound with `setBlendControl(rtSlot, &bc)`; the constant color is its
own call, `setBlendColor(r, g, b, a)`, and the write mask too, `setRenderTargetMask(mask)` (4 bits
per slot). Level 3 (Kyty `4733b7e`, read 2026-11-05: `GraphicsRun.cpp`
`hw_ctx_set_blend_control()`, `hw_ctx_set_blend_color()`, `hw_ctx_set_render_target_mask`;
`Graphics.cpp` `g_cx_reg_info1`; `HardwareContext.h` `BlendControl`):

- a PS5 command buffer writes `CB_BLENDn_CONTROL` one register at a time (`SET_CONTEXT_REG`
  header 0xC0016900, the slot from the offset), the blend color as one 4-register write starting
  at `CB_BLEND_RED` (0xC0046900, required by Kyty), and `CB_TARGET_MASK` on its own;
- **no handler for `SX_MRTn_BLEND_OPT`**, and Kyty stops on any context register it has no
  handler for ("unknown context register", `cp_op_set_context_reg()`): the titles Kyty ran never
  wrote it. An absence, not a proof;
- the PS5's register defaults (`g_cx_reg_info1` entry 59) set `CB_BLEND0_CONTROL` 0x20010001:
  blending off, color ONE / ZERO, **`SEPARATE_ALPHA_BLEND` set** with alpha ONE / ZERO. The
  PS5's object apparently writes the alpha equation and the flag as the game set them, where
  RADV sets the flag only when the two equations differ (both mean the same to the hardware).

## Board probe (2026-11-05, before the decision)

`tests/graphics/blend_probe.c`, plan `tests/plans/graphics-blendprobe.tests`, runs `20261105-150727-phase3-blendprobe`
(cases 1-9) and `20261105-151918-phase3-blendprobe` (10-16): raw `CB_BLEND0_CONTROL` /
`SX_MRT0_BLEND_OPT` writes on the NGG triangle, judged per pixel against a CPU blend model, A/B by
image CRC. No hang, no kernel message. Recorded in `docs/BOARD-FACTS/hardware-ngg-cp-shaders.md` ("Blending").

| Question | Result |
|---|---|
| Is `SX_MRT0_BLEND_OPT` read with RB+ not allowed? | **Yes, and obeyed.** With the CB blending ONE / ONE / ADD: SX 0x06000600 (`BLEND_DISABLED`, the SDK's default state) gives the image of blending off bit for bit; a word claiming "destination ignored" gives the source, one claiming "source ignored" gives the destination |
| Which SX words are safe? | 0 (`OPT_COMB_NONE`: the clear state, radeonsi on this chip) and RADV's computed word give the same image bit for bit (straight alpha, R8G8B8A8 and B8G8R8A8; ONE / ONE / ADD), right in every judged pixel |
| MIN / MAX and the factors | **Applied**: `COMB_MAX` with ZERO / ZERO gives 0 in every channel, not max(src, dst). RADV's `radv_normalize_blend_factor()` (factors forced to ONE) is how Vulkan's definition is met |
| Precision (straight alpha, one source, two backgrounds) | equal to the double-precision reference rounded to nearest in every channel, 0 off by 1 LSB |

What follows for the design:

- **A converted PS5 title does not write `SX_MRTn_BLEND_OPT`** (Kyty, level 3). On this board it
  then blends only if the SX word in the hardware state is one that does not restrict the CB,
  such as 0. With the SDK's default state as it is (0x06000600, copied from RADV's "blending
  off"), **every blend of a converted title would silently not blend.** So the default state
  must write SX 0 whatever the blend object carries; this is a fact about the console contract,
  not a preference.
- Once the default state holds 0, the SX word in the blend object is only RADV's RB+ hint. Its
  effect on time with RB+ not allowed is unmeasured (it may let the SX skip work, for example the
  destination read under "destination ignored"); it is a Phase 4 measurement, not a correctness
  need.
- MIN / MAX with factors other than ONE behave as AMD hardware does. A PS5 title written for this
  hardware family gets the same (the PS5's CB is not verified to match: level 3 at most). No
  rewrite keeps the game's meaning; RADV's rewrite would change it.

## Options

| | Model | Pros | Cons |
|---|---|---|---|
| **A** (recommended) | **The PS5's form**: a GNM blend control object (one per target slot) carrying **`CB_BLENDn_CONTROL` only**, `set_blend_control(slot, &bc)`, `set_blend_color(r, g, b, a)`, `set_render_target_mask(mask)` as three calls; **the default state writes `SX_MRT0..7_BLEND_OPT` = 0** (the clear state's and radeonsi's value) instead of RADV's 0x06000600 | What PS5 command buffers write, register for register; converted titles and SDK titles run on the same state; nothing to compute (no copy of RADV's RB+ tables); proven on the board (SX 0 = RADV's word, bit for bit) | The default state differs from RADV's in 8 registers (`SX_MRT0..7`: 0, not 0x06000600): an expected difference in every `draw_ib_test` comparison, and every board case must run again on it (blending off with SX 0 is what radeonsi does on this chip, not yet a run of ours). RADV's RB+ hint is not used: its time effect unmeasured |
| B | A, plus the object carries RADV's `SX_MRTn_BLEND_OPT` word computed from the equation (RADV's tables, without the rewrite) | Blend state = RADV's register for register; keeps whatever time the hint saves | A word PS5 titles never write, so the hint helps SDK titles only; a copy of RADV's tables to keep right; a wrong SX word is a silent wrong image (the board showed it) |
| C | One blend state struct per pipeline-like bundle (blend + mask + constants together, Vulkan's `VkPipelineColorBlendStateCreateInfo`) | One call | Not GNM: three separate objects and calls on the PS5 |

The SX default (0) is the same in A and B; B adds the hint on top. If Phase 4 shows the hint
saves real time, B is an addition to A's object later, with no API change.

## What A means concretely

```c
/* ---- blending (GNM BlendControl). Values = the hardware fields ([M-G10] gfx10.json BlendOp,
 * CombFunc): the GNM enums are said to be the same encoding (level 2, not verified) ---- */
#define ARIEL_BLEND_ZERO                     0u
#define ARIEL_BLEND_ONE                      1u
#define ARIEL_BLEND_SRC_COLOR                2u
#define ARIEL_BLEND_ONE_MINUS_SRC_COLOR      3u
#define ARIEL_BLEND_SRC_ALPHA                4u
#define ARIEL_BLEND_ONE_MINUS_SRC_ALPHA      5u
#define ARIEL_BLEND_DST_ALPHA                6u
#define ARIEL_BLEND_ONE_MINUS_DST_ALPHA      7u
#define ARIEL_BLEND_DST_COLOR                8u
#define ARIEL_BLEND_ONE_MINUS_DST_COLOR      9u
#define ARIEL_BLEND_SRC_ALPHA_SATURATE       10u
#define ARIEL_BLEND_CONSTANT_COLOR           13u     /* the _GFX6 codes: below GFX11 */
#define ARIEL_BLEND_ONE_MINUS_CONSTANT_COLOR 14u
#define ARIEL_BLEND_CONSTANT_ALPHA           19u
#define ARIEL_BLEND_ONE_MINUS_CONSTANT_ALPHA 20u
#define ARIEL_BLEND_FUNC_ADD                 0u      /* src * S + dst * D   (COMB_DST_PLUS_SRC) */
#define ARIEL_BLEND_FUNC_SUBTRACT            1u      /* src * S - dst * D   (COMB_SRC_MINUS_DST) */
#define ARIEL_BLEND_FUNC_MIN                 2u      /* min(src * S, dst * D): the factors apply (board) */
#define ARIEL_BLEND_FUNC_MAX                 3u      /* max(src * S, dst * D) */
#define ARIEL_BLEND_FUNC_REVERSE_SUBTRACT    4u      /* dst * D - src * S   (COMB_DST_MINUS_SRC) */

struct ariel_blend_control {
	uint32_t cb_blend_control;      /* CB_BLENDn_CONTROL, the game's equation as given */
};
/* Off, color ONE / ZERO / ADD, no separate alpha: CB 0 (the default state's value). */
void ariel_blend_control_init(struct ariel_blend_control *b);
void ariel_blend_control_set_enable(struct ariel_blend_control *b, bool enable);
int  ariel_blend_control_set_color(struct ariel_blend_control *b, uint32_t src, uint32_t func, uint32_t dst);
int  ariel_blend_control_set_alpha(struct ariel_blend_control *b, uint32_t src, uint32_t func, uint32_t dst);
void ariel_blend_control_set_separate_alpha(struct ariel_blend_control *b, bool separate);

bool ariel_cmd_set_blend_control(struct ariel_cmdbuf *cb, uint32_t slot, const struct ariel_blend_control *b);
bool ariel_cmd_set_blend_color(struct ariel_cmdbuf *cb, float r, float g, float b, float a);
bool ariel_cmd_set_render_target_mask(struct ariel_cmdbuf *cb, uint32_t mask);  /* CB_TARGET_MASK */
```

- The setters return -1 for a value outside the lists above (dual source and `BOTH_*` refused in
  this step).
- **No rewrite of the equation.** The game's factors are encoded as given; MIN / MAX keep them,
  and the hardware applies them (board probe). The `revsub` preset, which RADV rewrites
  (`radv_blend_remove_dst()`), is one documented expected difference in the CPU comparison.
- `set_separate_alpha` is the game's flag (GNM's `setSeparateAlphaEnable`), not derived. With it
  off, the alpha fields are written as 0, the way RADV does (the hardware uses the color equation).
- `set_blend_control(slot, &b)` writes `CB_BLENDn_CONTROL` only (one `SET_CONTEXT_REG` of one
  register, the form Kyty saw the PS5 write); slot 0..7.
- `set_blend_color` writes the four constants in one `SET_CONTEXT_REG` of 4 (RADV's and the
  PS5's form). The default state does not write them (the kernel's clear state: 0, as RADV).
- `set_render_target_mask(mask)` writes `CB_TARGET_MASK` only (32 bits, 4 per slot). The default
  state keeps 0x0000000F. Mask 0 does **not** switch `CB_COLOR_CONTROL` to `CB_DISABLE` or touch
  the pixel shader's registers (RADV does both, linked to its pipeline): one documented expected
  difference; the board test checks that the target is left untouched.
- **`ariel_cmd_gfx_default_state()` writes `SX_MRT0..7_BLEND_OPT` = 0** (was 0x06000600). Every
  other register of the default state is unchanged.
- Not in this step: dual-source blending, logic ops (`CB_COLOR_CONTROL.ROP3`), more than one
  color target bound (the slots exist, one target does), formats other than R8G8B8A8 / B8G8R8A8
  UNORM (sRGB, float, UNORM16: their export formats change), alpha to coverage, RADV's RB+ hint.

## CPU test (before the board)

`tests/graphics/draw_ib_test` gets a blend section: the NGG triangle in RADV's configuration
(`tri_vs_radv.asb`) + `tri_fs.asb`, one blend control built with the SDK calls per preset, the
blend color 0.25 / 0.5 / 0.75 / 1.0 when RADV writes it, replayed on the clear-state model and
compared with `blend_*`: **0 unexpected differences** for `alpha`, `premul`, `add`, `minmax`
(built with ONE / ONE, the factors RADV normalizes to), `const`, `srcsat`, `alpha_mask7`, `mask3`
(its PS user-SGPR difference is RADV's linking, listed) and `alpha_bgra`; the expected ones exact:
`SX_MRT0_BLEND_OPT` 0 where RADV has its word (every preset), `SX_MRT1..7` 0 where RADV has
0x06000600 (every draw of every section, the default state change), `revsub`'s rewrite, `mask0`'s
`CB_COLOR_CONTROL` / PS registers. Controls, each must be seen: a factor changed, the function
changed, `SEPARATE_ALPHA_BLEND` dropped, `ENABLE` dropped, the default state's SX back at
0x06000600 (the state that does not blend), the blend color not written, the mask written to the
wrong slot. Plus the setters' refusals (dual source, out of range).

## Board test (`tests/graphics/tri_blend_test`, from `blend_probe.c`, plan `tests/plans/graphics.tests`, gfx-ok)

The probe's draw and reference with the SDK's calls instead of raw registers: a background fill,
the step 1 triangle with a known color and alpha from `tri_fs`'s arguments, blended; per pixel the
CPU model (`blend_probe.c`: the exported FP16 source, the UNORM8 background, the clamp, rounding
to nearest), outside the background untouched. Presets: `alpha` (the launcher's), `premul`, `add`
(saturates), `const` (the blend color), `minmax` with factors other than ONE (applied), on
R8G8B8A8 and B8G8R8A8; tolerance 0 where every result is exact in UNORM8, 1 LSB elsewhere, the
histogram printed. Controls: blending off (the source overwrites), a swapped factor (source alpha
0.25: wrong where source and background differ), mask 0x7 (alpha kept), mask 0 (target unchanged),
the default state's SX at 0x06000600 (does not blend: the probe's finding as a standing check).
Then the whole `tests/plans/graphics.tests` again on the new default state (SX 0 with blending off), with
the `[hash]` A/B against the run before it: the images of every non-blending draw must not change.

## To decide

1. Option A: the PS5's one word (`CB_BLENDn_CONTROL`) in a GNM blend control object, separate
   blend color and target mask calls, and **the default state's `SX_MRT0..7_BLEND_OPT` at 0**
   (needed by converted titles in any option)? RADV's RB+ hint (B) left for a Phase 4 measurement.
2. The equation encoded as the game gives it, with no rewrite (MIN / MAX keep their factors, which
   the hardware applies; `revsub` a documented expected difference)?
3. `SEPARATE_ALPHA_BLEND` as the game's own flag (GNM), not derived from the two equations
   (RADV)? The CPU comparison builds its objects with RADV's rule, so the words still match.
4. Mask 0 leaves `CB_COLOR_CONTROL` and the pixel shader's registers alone (GNM's
   `setRenderTargetMask` writes one register), a documented difference from RADV?
5. Scope: R8G8B8A8 / B8G8R8A8 UNORM only; dual source, logic ops, MRT > 1 and other formats later?
