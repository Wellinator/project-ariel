# Phase 3, steps 4 and 5: varyings, texture in the PS, depth as a texture, the textured cube

Part of the Phase 3 record: [index](../README.md).

## Step 4: varyings, texture in the PS, depth as a texture (`sdk/PROPOSAL-texture.md`, approved 2026-11-05)

PS5 model (GNM): each shader binary says which outputs it writes / which inputs it reads; the
game builds the `SPI_PS_INPUT_CNTL` table for a (VS, PS) pair once
(`generatePsShaderUsageTable`) and writes it after the PS (`setPsShaderUsage`). RADV computes the
same table at draw time (`radv_emit_ps_inputs()`).

### 4a: varyings (done 2026-11-05)

1. **Reference** (`tools/radv_draw_ref`, `tri_uv.vert` / `tri_uv.frag`: smooth `vec2` at
   location 0 = one-hot of v0, v1; flat `vec2` at location 1 = one-hot of v0, v2):
   `radv_ref/tri_uv_*`; against the triangle, 12 registers and no packet (`tri_uv_diff.txt`).
2. **shaderc**: VS outputs / FS inputs at generic locations, smooth or flat; parameter and input
   indices are location ranks, as RADV; masks in the JSON and the `.asb` stage words. Code =
   RADV's for both stages (`make radv-cmp`).
3. **SDK**: `ariel_vs.param_mask`, `ariel_ps.input_mask / flat_mask`, `ariel_ps_inputs_init()`,
   `ariel_cmd_set_ps_inputs()`; limits 32 / 32. `draw_ib_test`: **tri_uv and tri_tex = RADV**
   (961 / 962 registers equal, the 30 expected differences, 0 unexpected); controls seen (entries
   swapped, FLAT_SHADE dropped, table not written, table from a VS without outputs, that VS bound,
   NUM_INTERP + 1, another table address).
4. **Board** (`tri_uv_test`, run `20261105-090657-phase3`, 44/44 with steps 1-3): 2560x1080 and
   1000x600, 10 iterations: flat B / A **exact**; smooth R / G within the derived one step of
   the barycentric weight through FP16 round-toward-zero; outside = clear; padding, guards, two
   read paths. Observed: **the CB converts FP16 -> UNORM8 by round-to-nearest** (99.998 % of
   6.9 M channels equal it, 130 one step away; truncation matches 50 %); **FLAT_SHADE puts the
   provoking vertex in P0**: with v0 provoking it changes nothing (`v_interp_mov_f32 P0` reads
   v0 either way), with `PROVOKING_VTX_LAST` 1 the flat value is v2's, and v0's without it.
   Controls seen: provoking vertex last, table swapped, FLAT_SHADE dropped (over a last provoking
   vertex), a VS without outputs (inputs default to 0).
   Added for Part III (`--load-pairs`, run `20261107-213039-phase3`): the same table loaded as
   `{offset, value}` pairs by LOAD_CONTEXT_REG_INDEX offset_and_data (AMD PAL; the form a PS5
   title's `sceAgcDcbSetCxRegistersIndirect` writes) over a SET_CONTEXT_REG of the swapped table:
   every pixel right; the control (pairs swapped) seen. The same for SH (`--load-sh-pairs`, the
   VS's argument SGPRs over the other triangle's, `20261107-213931-phase3`) and uconfig
   (`--load-uc-pairs`, VGT_PRIMITIVE_TYPE over a point list, `20261107-214309-phase3`), controls
   seen.

### 4b: texture in the PS (done 2026-11-05)

No new SDK call: a PS with a resource table (TABLE32, `.asb` v4) plus the 4a input table.
Reference `radv_ref/tri_tex_*` (`radv_draw_ref --tex`): against the triangle only the set's
address in a PS user SGPR and the barrier's `ACQUIRE_MEM` (GLV / GL1 invalidate, covered by the
frame-start acquire); `draw_ib_test`: tri_tex = RADV (0 unexpected), another table address seen.

**Board** (`tex_test`, run `20261105-091202-phase3`): a (W/2)x(H/2) linear RGBA8 hash texture,
nearest, through the PS's table in a va32 heap; a big triangle clipped by an inner scissor at odd
offsets; `uv = p * 0.5 + 0.5` puts every pixel center 1/4 or 3/4 into texel (x / 2, y / 2).
2560x1080 and 1000x600, 10 iterations with a new pattern each: **every pixel inside the scissor
= its texel, bit-exact** (1 547 019 px), outside = clear, padding / guards intact, two read paths.
Controls: the other table (complement texture: 100 % of the inside wrong), LINEAR filtering
(100 %: the hash neighbors always differ), a B8G8R8A8 descriptor on RGBA data (99.6 %: the rest
have R = B).

### 4c: depth read as a texture (done 2026-11-05)

`ariel_desc_image_from_depth()` (GNM `Texture::initFromDepthRenderTarget`): RADV's sampled
descriptor of a depth image without HTILE is the linear `R32_FLOAT` one with `SW_MODE` 24
(`desc_ref/radv_desc_depth.txt`, `radv_desc_ref --depth`); D16 has `FORMAT` 16_UNORM. `desc_test`:
6 of 6 equal to RADV (D32 / D16 x 3 sizes), controls (linear descriptor, other format) seen.
`depth_read.comp` (compute, code = RADV's) samples it at each texel center and stores the float
bits.

**Board** (`tri_depth_test --readback`, run `20261105-091728-phase3`, 56/56 with steps 1-4b):
after step 3's frame (A near, B far), a third frame reads the depth target as a texture. **D32:
every judged pixel bit-exact** (0.25 / 0.75 / the clear value, 2 764 640 px at 2560x1080; also
1000x600, clear 0.5, 10 iterations); **D16: f == word / 65535.0f exactly in every pixel**
(observed). The frame fence + next frame's acquire are enough between the DB and the texture
reads. Control: the same surface through the linear descriptor: the draw and the histogram stay
right, 27.6 % of the pixels read wrong (the layout is what the check sees). This closes step 3's
deferred per-pixel depth check. The same-submission DB -> texture barrier is not needed yet.

**Step 4 is done.**

## Step 5: the textured cube with depth (closes the phase, tag `phase3-done`)

Status: **done** (tag `phase3-done`, 2026-11-05): 5a to 5c offscreen, 5d on screen (run
`20261105-123014-phase3-kms`, 4/4).

Proposal first: `sdk/PROPOSAL-cube.md` (vertex input, index buffer and indexed draw, a constant
buffer for the VS, culling), then `draw_ib_test` against a RADV reference, the board offscreen
with a CPU reference, and `cube_kms` on screen. Checklist: `TODO/part1-phases-0-5.md`.

**Survey done, proposal approved (2026-11-05, every recommended option).** Reference: `cube.vert` (static vertex
input, binding 0 stride 20, a uniform buffer with the matrix) + `tri_tex.frag`, recorded by
`tools/radv_draw_ref --cube` (`make cube`) into `radv_ref/cube_*` with five one-change variants
(no cull, cull front, CW, vertex offset 4, 32-bit indices). Against `tri_tex`, RADV's state differs
in 29 registers (18 of them step 3's depth, already in the SDK) and the draw packet becomes
`DRAW_INDEX_2`; culling is `PA_SU_SC_MODE_CNTL` alone, the index size `VGT_INDEX_TYPE` alone, the
vertex offset one VS user SGPR alone. ACO's VS (`cube_vs_aco.txt`) loads one V# per binding from its
own table pointer and fetches with untyped `buffer_load ... idxen`, the attribute offset in the
instruction. Details and options: the proposal.

Decided on 2026-11-05 after the alignment review (`docs/PS5-ALIGNMENT.md`, `docs/DECISIONS.md`):

- Vertex input has the PS5 shape: a table of strided vertex buffers (one V# per binding) plus
  an attribute layout fixed at compile time, with the fetch inside the vertex shader. RADV
  emits the same for a static vertex input state (`radv_nir_lower_vs_inputs.c`), so the code
  stays comparable. A raw buffer read by `gl_VertexIndex` was the alternative, not taken.
- No new call may depend on legacy VS registers: the vertex stage becomes NGG next, without an
  API change.

### 5a: shaderc, `.asb` v5, the loader, the base vertex (2026-11-05, CPU)

- `ariel_shaderc --vertex-binding / --vertex-attrib`: the fetch ported from RADV for a static
  vertex input (`tools/shaderc/README.md`, "Vertex input and the base vertex"). `cube.vert`
  compiles to RADV's 31 instructions (in order with RADV's argument layout; the same multiset as
  shipped, `make radv-cmp`), versioned as `aco/cube_vs.*`.
- Every VS that reads `gl_VertexIndex` now has the base vertex SGPR (`VERTEX_OFFSET`, proposal
  3A): `aco/tri*_vs.*` recompiled, their `.asb` are v5; the board tests and `draw_ib_test` write
  vertex offset 0 with `ariel_cmd_set_vertex_offset()` (RADV's `firstVertex`), and
  `draw_ib_test` now compares that SGPR: 966 registers equal, 0 unexpected; controls: offset not
  written, offset 1.
- `.asb` v5 (`sdk/include/ariel/shader.h`): v4 + the vertex layout at bytes 384..507, the PS5's
  attribute dword shape (binding [4:0], GFX10 format [13:5], offset [25:14]; bit 26 reserved, 0;
  the location in [31:27] is Ariel's own field).
  `gfx_blob_test cube_vs.asb`: the layout read back exactly (location 0 = 0x940, location 1 =
  0x08030800), the user table s0 `VB_TABLE32` @0, s1 `VERTEX_OFFSET`, s2 `TABLE32` @8; 16 targeted
  corruptions refused for their reason (stride, offset, format, duplicate location, binding,
  the reserved bit 26 (added by the review after 5c), unused binding, counts, address32_hi, reserved words, missing `VERTEX_OFFSET`, alignment); a
  vertex window other than the device's refused by `ariel_blob_check_device()`; every single-bit
  flip of the code (1312) and header (4096) refused.
- Changes from the proposal's text (stride not in the code, "in order" only with RADV's layout,
  v5 for every step 5 VS, two struct fields to confirm): `sdk/PROPOSAL-cube.md`, top.

### 5b: the SDK calls against RADV (2026-11-05, CPU)

- `ariel_desc_vertex_buffer()`, `ariel_vertex_table_put()`, `ariel_cmd_set_index_size()`,
  `ariel_cmd_draw_index()`, `ariel_primitive_setup_init()` + `ariel_cmd_set_primitive_setup()`
  (`sdk/include/ariel/desc.h`, `draw.h`).
- `draw_ib_test`, section 8: the cube recorded as a game would (vertex buffer table and the VS's
  own table in the argument block, vertex offset 0, the PS's table, 16-bit indices, cull back, D32
  depth LESS) at RADV's addresses, replayed against `radv_ref/cube` and each one-change variant
  (`cube_nocull`, `cube_front`, `cube_cw`, `cube_u32`, `cube_vo4`): **959 registers equal, 31
  expected differences, 0 unexpected** in all six. The 31: the step 1-4 list (30) and the VS's
  table address, compared by meaning (ours = RADV's union set + 80, where RADV keeps the UBO).
  (32 since the index size is the PS5's packet: "`ariel_cmd_set_index_size()` emits that
  packet", under 5d.)
  Controls, each seen: `CULL_BACK` dropped, `FACE` flipped, 32-bit indices against the 16-bit
  reference, the vertex offset not written, the draw left as `DRAW_INDEX_AUTO`, the VS table at
  RADV's own address (another descriptor), `MAX_SIZE` 36 -> 37, the index address + 2. Refused
  by `draw_index`: no index size, the size not set again after a `draw_auto`, a misaligned or
  non-canonical address, count 0, size 8. `ariel_vertex_table_put()` refuses a binding the VS
  does not have and a V# with another stride than the compiled one.
- `desc_test`: the vertex V# against `radv_write_vertex_descriptor()` field by field (RADV keeps it
  in its upload buffer, outside the IB dump): word 3 = 0x11014FAC, `STRIDE`, `NUM_RECORDS` in
  vertices; stride 0 -> `OOB_SELECT` RAW and bytes; refusals (stride 16384, 49-bit address,
  0 records), controls (another stride, another count).

### 5c: the cube on the board, offscreen (2026-11-05, run `20261105-110202-phase3`, 68/68)

`cube_test.c` draws the cube with the SDK calls above (vertex buffer table, VS table with the
matrix UBO, PS table, 16-bit `draw_index`, cull back, D32 LESS) into a linear 2560x1080 target and
judges every pixel against a double-precision reference: Vulkan's facing rule (checked against
the face normals in view space), the depth test, perspective-correct uv, the nearest texel of a
4x4 two-color checker unique to each face. A pixel is judged 1/32 px away from every projected
triangle edge and every projected checker line (a straight line on the screen for a planar face;
in texels 2.4e-4 .. 1.6e-3, printed). Depth is read back through 4c and judged within
|grad z| / 32 + 2^-20. Even iterations show three faces, odd ones the other three.

| Case | Result |
|---|---|
| `cube-draw`, `cube-repeat` (10 iterations) | 214 k cube pixels per frame, **0 wrong**; depth largest error 2.0e-6 (bound 3.7e-5); all six faces judged |
| `cube-1000x600` | 66 k cube pixels, 0 wrong; depth 3.8e-6 (bound 6.6e-5) |
| `cube-cull-none` (the depth test hides the back faces), `cube-u32`, `cube-vo24` | the same image, 0 wrong |
| control `cull-front` | every judged cube pixel wrong (the inner faces) |
| control `nocull-nodepth` | 84 k .. 97 k wrong (back faces drawn later overwrite) |
| control `index` (one index of the most covered triangle) | 57 k .. 72 k wrong, on that face only |
| control `no-vertex-offset` (data 24 slots later, offset 0) | every cube pixel wrong (zero vertices: nothing drawn) |
| control `stride` (V# stride 24, past `ariel_vertex_table_put()`) | 195 k .. 203 k wrong on the cube, 42 k outside |
| control `records12` | the faces of vertices 12..23 (-Y, +Z, -Z) vanish, the others untouched: the structured bounds check |

The depth error is not FP32's: |grad z| x 1/512 px = 2.3e-6, the vertex snapping, matches the
2.0e-6 seen (`docs/BOARD-FACTS.md`). Changes from the proposal's plan (three faces per view, not
five; two controls reshaped; added variants): `sdk/PROPOSAL-cube.md`, top.

### 5d: the cube on screen (done 2026-11-05, run `20261105-123014-phase3-kms`, 4/4)

`cube_kms.c`: the draw of `cube_test` into the two scanout buffers (B8G8R8A8 color targets, as
`tri_kms`), one D32 depth target in VRAM cleared every frame, the model turning 0.75 degree of yaw
per frame with the pitch swinging between +28 and -28 degrees, so all six faces come into view.
The reference moved to `cube_ref.h`, shared with `cube_test` (re-run on the board after the move:
`20261105-110852-phase3`, the same numbers). The verdict does not depend on watching: frame 0 and
the last frame are judged in every pixel, every frame is spot-checked before its flip (the center
of every checker cell of the visible faces and a 5x5 grid), flips delivered, `drmModeGetCrtc`.
Since 2026-11-16 `tri_kms` and `cube_kms` also write the frame they just checked, before its
flip, when `ARIEL_FRAME_DUMP` is set (`frame_dump.h`, the titles' format of
`system/libs/videoout.c`, linear B8G8R8A8), at the seconds in `ARIEL_FRAME_DUMP_AT`;
`tools/ariel.py` downloads them and makes PNGs (`tools/texc/frames_png.sh`), with no change to
the verdict (`tri-kms-shot`, `cube-kms-shot`). Checked offline: a 67x33 frame with a 96-pixel
pitch written by `frame_dump_write()` comes back from `texc --detile` with 0 of 2211 pixels wrong;
the same file declared R8G8B8A8 (the control) has 2194 wrong.
Plan: `tests/plans/graphics-kms.tests` (`cube-kms-no-draw`, the control, then `cube-kms`); it needs the
screen and sudo, so the author runs it.

What is checked without the screen (`cube_kms --dry-run`, part of `make check`): over the 1440
frames after which the rotation repeats, at 2560x1080, the reference setup succeeds on every
frame; against a framebuffer holding only the clear color (what the no-draw control leaves) the
spot check sees the missing cube on **1440 of 1440 frames** (15 to 50 cube samples judged per
frame; one to three faces visible); on 8 frames painted from the reference the full check and the
spot check find nothing wrong, and the clear-only framebuffer is wrong in every cube pixel. This
says nothing about the GPU: it shows that the reference and the two checks agree with each other
at every pose, so a failure on screen is the draw's, not the test's. A reference error (a uv
outside its face's region) ends the program as a setup error instead of counting as wrong pixels.

**On screen** (run `20261105-123014-phase3-kms`, the author's window): `cube-kms`, 30 s at
2560x1080 @ 59.978 Hz. Frame 0 had 214 377 judged cube pixels and 0 wrong. The last frame (1801)
had 214 587 judged and 0 wrong. The spot check was right on 1801 of 1801 frames before their flip
(69 596 cube samples). There were 1801 flips in 30.03 s (60.0 per second). Every scanout check
showed our buffer, and the kernel printed no amdgpu message. Control `cube-kms-no-draw`: the
missing cube was seen on 481 of 481 frames and in both full checks. `tri-kms` and its control
passed again in the same run. Visual question: yes (a turning cube, solid checker faces, clean
edges, no flicker).

**What is already proven offscreen** (2026-11-05, run `20261105-114609-phase3`, the whole plan
74/74). `cube_test` now takes the screen's two differences from 5c: `--bgra` (the target
B8G8R8A8_UNORM, the scanout's byte order: each judged cube pixel must hold its texel's bytes B, G,
R, A; the clear is a raw CP DMA fill in both formats) and `--poses K,...` / `--spread N` (frames of
`cube_kms`'s rotation, `cube_frame_matrix()` now in `cube_ref.h`, used by both programs). The
poses were picked from a CPU survey of the 1440 frames (one face visible on 144, two on 616,
three on 680; no reference failure): 0 and 720 (three faces), 60 (two), 92 (three, -Z almost
edge-on: a sliver with no judged pixel, |grad uv| 36 texel/px), 175 (two, -X near edge-on: 1.5 k
judged pixels at 1.6 texel/px), 180 (one, -Z) and 900 (one, +Z). `cube_test --ref-only` checks the
reference at these poses in `make check` (1000x600, cull none; a pose outside the rotation
refused).

| Case | Result |
|---|---|
| `cube-bgra`, `cube-bgra-1000x600` | the 5c image in B8G8R8A8, 0 wrong; depth 2.0e-6 / 3.8e-6 (as 5c) |
| `cube-bgra-poses` (7 poses), `-1000x600` | 0 wrong at every pose; faces judged +X -X +Y +Z -Z |
| `cube-bgra-spread` (48 poses, every 30th frame of the rotation) | 0 wrong at every pose; all six faces judged |
| control `rgba-ref` (B8G8R8A8 target judged in R8G8B8A8 order) | wrong in exactly the judged cube pixels whose color has R != B (214 377 and 78 684), none of the others, nothing outside |

Not every texel color tells the two byte orders apart: 3 of the 12 have R == B (-Y's 0x602060,
both of -Z), so the control requires the wrong set to be exactly the R != B pixels, and a swap on
-Z alone would go unseen (pose 180 shows only -Z). Depth: at every pose the largest error is 4 to 6
% of that pose's bound |grad z| / 32 + 2^-20, about 1/600 px of the depth gradient, the vertex
snapping of 5c again; the largest absolute value, 2.2e-3, is at pose 92 on the edge-on sliver
(bound 4.6e-2). What only the screen proves now: scanout of these buffers and the flips
(`tri_kms` passed both), the BO list with only the scanouts plus the always-valid heaps, and the
depth target reused across frames.

**The PS5's index-size packet (2026-11-05, run `20261105-123435-phase3-idxtype`, 3/3).** `cube_test --index-packet`
draws the cube with 32-bit indices whose size is set only by a raw `INDEX_TYPE` packet (0x2A,
header 0xC0002A00, body 1), after `ariel_cmd_set_index_size(16)`. Controls: the same draw without
the packet (the indices read as 16-bit, must be wrong), and `set_index_size(32)` followed by the
packet with 16 (wrong only if the packet overrides the register). Plan
`tests/plans/graphics-idxtype.tests`. The packet has never been sent on this board (RADV uses it only on
GFX6-8), so the author ran it near the board. **The packet works on this firmware, both ways.**
After `set_index_size(16)`, the packet with 32 gives the cube right in every judged pixel (depth
2.0e-6, as 5c). The control without the packet is wrong (198 570 and 214 348 cube pixels). The
control `set_index_size(32)` + packet 16 is wrong in **exactly the same pixels with the same
values**: the packet leaves the hardware in the same state as the register write. No hang, no
kernel message.

**`ariel_cmd_set_index_size()` emits that packet (2026-11-05, `sdk/PROPOSAL-index-type.md`,
option A).** The call records the PS5's two dwords, `0xC0002A00` and 0 (16-bit)
/ 1 (32-bit), instead of RADV's `SET_UCONFIG_REG_INDEX` write of `VGT_INDEX_TYPE`; same
signature, same recorder rules. `draw_ib_test` replays packet 0x2A as a write of
`VGT_INDEX_TYPE` = its body (the equivalence the run above shows) and requires the body's bits
outside `INDEX_TYPE` [1:0] to be 0. Against RADV, the cube and its five variants: **959
registers equal, 32 expected differences, 0 unexpected**; the 32 are 5b's 31 plus exactly one,
the packet form (RADV 0x7A, ours 0x2A), the value being compared register for register.
Controls, each seen: the packet with the other size (1 unexpected, `VGT_INDEX_TYPE` 0 against
1), the packet left out (the register is the previous user's: missing), a nonzero reserved bit
(bits 2 and 31: the IB compared with itself differs only by the reserved-bit check, 1
unexpected; the unchanged IB by nothing). The test also failed as a whole on the SDK before the
change (the register write is not the packet), and sees a swapped body, a count of 1 and a
reserved bit planted in `draw.c`. `cube_test`'s `--index-packet` cases, the board's proof above,
now write the register themselves with RADV's dwords (`emit_index_type_register()`, test only)
after the SDK call, then the raw packet: the state they test is the one of that run.
**On the board (2026-11-05, run `20261105-131737-phase3`, 74/74):** `tests/plans/graphics.tests` again
with the packet in the SDK, on the legacy VS (the default of that commit, 2026-11-05). Every log
equals the one of run `20261105-114609-phase3` line for line except two things: the desktop's
free VRAM, and the command buffer of every cube case, 696 dwords instead of 697 (the two-dword
packet in place of the three-dword register write; the triangle cases, which set no index size,
keep their 489). `cube-u32` is the 32-bit case. Not run again: `tests/plans/graphics-idxtype.tests` with
the changed test.

### Review after 5c (2026-11-05)

The step 5 work was re-read against the sources, rebuilt from scratch and re-run: `make check`,
`make test` (20 compiled, 20 refused), `make radv-cmp` (all equal to RADV, controls seen) and the
board plan (`20261105-112656-phase3`, 68/68, the cube's numbers unchanged). One defect in the
format check: an attribute dword
with bit 26 set (the position of the PS5 dword's fetch-index flag, reserved here) was accepted by
`ariel_vertex_layout_check()`; it is refused now, with its case in `gfx_blob_test`. Documents
corrected: the fetch is an untyped buffer load for 32-bit channels (`docs/PS5-ALIGNMENT.md` said
typed), the VS code is RADV's in order only with RADV's argument layout (`docs/DECISIONS.md` said
"exactly"), the deviation rows for the attribute dword and the index size.
