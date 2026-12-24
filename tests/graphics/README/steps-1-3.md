# Phase 3, steps 1 to 3: the triangle, resource descriptors, depth

Part of the Phase 3 record: [index](../README.md).

## Step 1: one triangle

Parts:

1. **Shaders** (done, 2026-11-04): `tri.vert` (positions from the argument block,
   picked by `gl_VertexIndex`) and `tri.frag` (color from the argument block),
   compiled by `ariel_shaderc` as a legacy VS and a PS. The code equals RADV's
   (`RADV_DEBUG=nongg`, gfx1013 drm-shim) except for our ABI (no ring offsets; until step 5
   no base vertex either): `tools/shaderc/README.md`, "Graphics".
2. **Blob format and state**:
   - (a) done, 2026-11-04: **`.asb` v3**, one blob per stage (VS or PS), as the PS5
     ships one binary per shader stage and the game pairs them at draw time (decision
     2026-11-04: the option closest to the PS5, no pipeline object). The v2 user-SGPR
     table plus 8 stage words (VS: VGPR_COMP_CNT, position / parameter exports; PS:
     SPI_PS_INPUT_ENA/ADDR, SPI_SHADER_COL_FORMAT, NUM_INTERP, Z_FORMAT). The loader
     (`sdk/src/gfx.c`, rules and sources in `sdk/include/ariel/gfx.h`) recomputes
     SPI_SHADER_PGM_RSRC1/2 with the stage's own bit layout (MEM_ORDERED is bit 27 in
     the VS, 25 in the PS, 30 in compute) and refuses anything else. `tri_vs.asb`:
     RSRC1/2 `0x082c0001 / 0x0000000c`; `tri_fs.asb`: `0x022c0000 / 0x00000008`, equal
     to values computed by hand from `gfx10.json`.
     `gfx_blob_test` (`make check`): 34 targeted corruptions refused for the right
     reason (stage words, relabelled stages, compute fields, wave32, RSRC bits at
     another stage's position, kernarg entries, input VGPRs the counts cannot hold,
     invalid export formats, ...), an allowed mode bit toggled is accepted, every
     single-bit flip of code and header is refused, and a v2 compute blob still parses.
   - (b) done, 2026-11-04 (CPU only): the draw API, `sdk/include/ariel/draw.h`, a stateful
     recorder in the GNM style (proposal `sdk/PROPOSAL-draw.md`, option A approved):
     `ariel_cmd_gfx_default_state()` (`CONTEXT_CONTROL` + `CLEAR_STATE` + RADV's GFX10
     preamble + the step 1 fixed-function state + `VGT_FLUSH` for the NGG -> legacy switch),
     `ariel_cmd_set_vs/ps()`, `_set_vs/ps_args()`, `_set_color_target()`, `_set_viewport()`,
     `_set_scissor()`, `_draw_auto()`. VS / PS / color target objects carry their register
     values, computed once (device-dependent ones from the kernel's device info with Mesa's
     formula: late alloc, VS CU mask, `GE_PC_ALLOC`, binner count, L2 policies).
     **Reference = RADV itself**: `tools/radv_draw_ref` records the same triangle with RADV on
     the gfx1013 drm-shim (legacy VS, linear target) and `radv_ref/` keeps the IBs it
     submitted. `draw_ib_test` (`make check`) replays RADV's IBs and ours on a register model
     that starts from the kernel's clear state (`kernel/clearstate_gfx10.h`; SH / UCONFIG
     registers start unknown = left by the previous user) and compares the state at the
     draw: **965 registers equal (175 written by one side), 30 expected differences, 0
     unexpected** (966 / 176 since step 5a: the base vertex SGPR is now compared and equal).
     The 30: `RSRC2.USER_SGPR` of VS and PS (our ABI has no ring offsets, and before step 5 no
     base vertex, so RADV's arguments start 3 (now 2) / 2 SGPRs later; the arguments themselves are
     compared and equal), and the HS / ES / LS and compute registers RADV's preamble also
     writes (stages the draw does not use). Also checked: the 49 register addresses the SDK
     names against `gfx10.json`; `CLEAR_STATE` before any context write; `SQ_NON_EVENT` right
     before `GE_MULTI_PRIM_IB_RESET_EN`; `VGT_FLUSH` before the draw; draw packets equal; the
     linear row pitch against RADV's at 2560 px (10240 B) and 1000 px (4096 B). Controls,
     each seen: a context packet dropped, a value changed, an SH packet left to the previous
     user, `CLEAR_STATE` dropped, no default state, one ulp in the viewport scale, another PS
     argument, the VS never bound.
     Findings while sourcing: the kernel puts `PA_SC_TILE_STEERING_OVERRIDE` into the clear
     state (`gfx_v10_0_cp_gfx_start()`), so `CLEAR_STATE` restores it; GFX10 (not 10.3) has
     no custom pitch for linear color targets, the CB derives it from `MIP0_WIDTH` (width
     aligned to 64 px at 4 B/px, addrlib), the same rule as the scanout buffers; RADV keeps
     binning on (`BINNING_ALLOWED`) on this chip, and so does the SDK (the desktop's state).
     What RADV emits and the SDK does not: `ACQUIRE_MEM` (the ring's frame start has one),
     its own fence init (`WRITE_DATA`), an L2 prefetch of the shader code (`DMA_DATA`) and
     `PIPELINESTAT_START` (queries).
     After the draw, no new flush: the frame fence (`RELEASE_MEM CACHE_FLUSH_AND_INV_TS` + GL2
     write-back) is RADV's GFX10 CB/DB flush (`radv_cs.c`); part 3 proves it on the board.
3. **Board test without the screen** (done, 2026-11-04, run `20261104-212500-phase3`, plan
   `tests/plans/graphics.tests`, all 7 passed; gfx-ok, the desktop running on the same ring):
   `tri_test` draws into a linear VRAM target with a 64 KiB guard on each side. Per iteration,
   frame 1 = CP DMA clear + the triangle exactly as `draw_ib_test`'s `record()` + the ring's
   fence; the CPU then reads the target straight from VRAM; frame 2 = CP DMA copy to the cached
   GTT readback heap, which must equal the direct read. The color alternates between two and the
   clear value changes every iteration. Reference on the CPU: the viewport transform with the
   SDK's float values, pixel centers classified by signed distance to the edges; centers within
   1/32 px of an edge are counted, not judged.
   Results: 2560x1080, every one of 345 560 inside pixels has the color, all 2 419 160 outside
   pixels keep the clear value, guards intact, direct read = GPU copy, 10 iterations in a row.
   Moved by (333, -101.5) px and at 1000x600 (pitch 4096 B: the row padding stays clear, so
   the hardware uses the pitch the SDK computes) the same. So the frame fence
   (`RELEASE_MEM CACHE_FLUSH_AND_INV_TS` + GL2 write-back) is enough for the CPU to see the CB's
   writes. Controls, each detected: no `DRAW_INDEX_AUTO` (all clear), GPU triangle moved 16 px
   (8 567 inside pixels unwritten, 8 568 outside written), the other color.
   Observed at edges (not claimed as a rule, no source checked): centers exactly on the top
   edge are drawn, on the left diagonal drawn, on the right diagonal not, which is what a
   top-left rule gives. Not a control on the board: drawing without the default state (the
   registers would hold the desktop's state; `draw_ib_test` covers that defect on the CPU).
4. **On screen**: the same draw into a scanout buffer and a flip.
   - Prep (done, 2026-11-04): the scanout is DRM XRGB8888 (bytes B, G, R, X), so the SDK
     gained `ARIEL_COLOR_B8G8R8A8_UNORM`. RADV's IBs for the same draw into a B8G8R8A8 target
     (`radv_ref/tri_bgra_*`, `radv_draw_ref --bgra`) differ from the R8G8B8A8 ones only in
     `CB_COLOR0_INFO.COMP_SWAP = SWAP_ALT` (`ac_translate_colorswap()`; same
     `SPI_SHADER_COL_FORMAT`); `draw_ib_test` checks ours against them (0 unexpected) with a
     cross control (the R8G8B8A8 IB against RADV's B8G8R8A8 one: `CB_COLOR0_INFO` seen).
     On the board (`tri_test --bgra`, run `20261104-213008-phase3`): 2560x1080 and 1000x600
     pass like R8G8B8A8; both colors have R != B, so the swap is real.
   - Done, 2026-11-04 (run `20261104-213759-phase3-kms`, plan `tests/plans/graphics-kms.tests`, both
     passed): `tri_kms` draws into the two XRGB8888 scanout buffers themselves (each one a
     B8G8R8A8_UNORM color target; the scanout pitch and the target's pitch rule agree, checked:
     10240 B) and flips on vblank, the triangle sliding +-600 px. 30 s: 1801 flips at 60.0 per
     second, the spot check (26 samples) right on every frame before its flip, frame 0 and the
     last frame right in every pixel, our framebuffer on the CRTC at every scanout check; seen
     on the monitor (yellow triangle, clean edges, no flicker). Control (no draw, 8 s): the
     missing triangle seen on all 481 frames and in both full checks.
     The CPU reference is shared with `tri_test` (`tri_ref.h`).

**Step 1 is done**: a triangle drawn by PM4 the game writes, on screen, with no Vulkan.

## Step 2: resource descriptors (option A of `sdk/PROPOSAL-descriptors.md`)

The cube needs a vertex buffer and a texture, so shaders must read memory through descriptors.
PS5 model: the game builds descriptors on the CPU, writes them into a resource table in its own
memory, and gives the shader one pointer to the table in user data.

Parts:

1. **D1, encoders** (done, 2026-11-04, CPU only): `sdk/include/ariel/desc.h`. Each object is
   the descriptor (GNM's Buffer / Texture / Sampler): `ariel_desc_buffer()` (raw V#, 16 B),
   `ariel_desc_image()` (2D linear T#, 32 B, plus the row pitch the data must use),
   `ariel_desc_sampler()` (S#, 16 B). Reference = RADV itself: `tools/radv_desc_ref` gets
   RADV's descriptors on the gfx1013 drm-shim through `vkGetDescriptorEXT`
   (`desc_ref/radv_desc.txt`). `desc_test` (`make check`): **24 buffers, 16 images (4 formats x
   4 sizes) and 5 samplers equal to RADV's bit for bit**, image row pitch equal to RADV's;
   controls (range + 4, width + 1, BGRA encoded as RGBA, U/V swapped, max LOD + 1/256) each
   detected; bad arguments refused.
   Learned: RADV's sampled-image slot is 64 B (T# + a zero FMASK descriptor); linear textures
   follow the CB's pitch rule (width aligned to 64 px at 4 B/px); TRUNC_COORD is set only when
   both min and mag filters are nearest.
2. **D2, the resource table in the blob and the 32-bit pointer** (done, 2026-11-04; the
   addendum to the proposal approved: pointer in the argument block, `.asb` v4, `ariel_table_put`).
   - Tables live in the 32-bit VA window: `ariel_heap_create_va32()` (`AMDGPU_VA_RANGE_HIGH |
     32_BIT`, RADV's flags); `ariel_device.address32_hi` from libdrm. On the board (run
     `20261104-215132-phase3`): address32_hi = 0xffff8000, heaps at 0xffff800000000000, the CP
     writes and reads them (`va32_test`, no-GPU control detected).
   - User-SGPR kind `TABLE32` (compute.h): 1 SGPR = the low half of a u64 table address in the
     argument block; `ariel_cs_abi_user()` refuses an address whose high half is not the
     shader's address32_hi.
   - `.asb` v4 (shader.h), any stage: v3 + `address32_hi` + the layout (up to 16 bindings
     `{binding, kind, count, offset}`, slots 16 / 64 / 16 B, alignment 16 / 32 / 16 as RADV);
     code at 512. The loader refuses a blob compiled for another address32_hi
     (`ariel_blob_check_device()`). `asb_pack.py` writes it from a `"resources"` object; v1..v3
     blobs come out byte-identical.
   - `ariel_table_put_buffer/image/sampler()` (desc.h) write a descriptor at its binding's
     offset, refusing a wrong kind, an unknown binding or an element out of range.
   - `res_blob_test` (`make check`, format fixtures in `res/`, code borrowed and never run):
     parse, layout, device check, TABLE32 in and out of the window, table writes, 15 targeted
     corruptions each refused for its reason, all 3072 single-bit header flips refused.
3. **D3, shaderc** (done, 2026-11-04, CPU only): `ariel-shaderc` accepts storage buffers,
   uniform buffers, `texture2D` and `sampler` in set 0. Texture and sampler are separate, as
   PSSL / HLSL declare them (`Texture2D` + `SamplerState`); combined samplers, storage images
   and other sets are refused.
   - Table layout = RADV's set layout (`radv_CreateDescriptorSetLayout`: bindings sorted, two
     passes by alignment 32 / 16, size per kind), written to the `.json` as `"resources"` and
     packed into the `.asb` v4.
   - Lowering = a port of `radv_nir_lower_descriptors.c` for one set: the set pointer is the
     first user SGPR (`table32`, before the push constants, where RADV puts the set), widened
     with the `address32_hi` baked in at compile time (0xffff8000, the board's); buffer
     descriptors loaded with SMEM; then RADV's `nir_lower_tex` / `nir_lower_image` /
     `ac_nir_lower_tex_coords` / `ac_nir_lower_image_tex`. The argument block starts with the
     u64 table address.
   - Checked against RADV: `desc_read.comp` (an output buffer, a texture and a sampler; each
     thread samples the center of one texel at LOD 0 and stores RGBA8) gives the same table
     layout (image at 0, buffer at 64, sampler at 80, 96 B) and **the identical 60-instruction
     sequence (316 B)** as RADV on the gfx1013 drm-shim (`tools/aco_probe --set0
     "0:ssbo,1:texture,2:sampler"`), SGPRs renumbered by our ABI. Output in `aco/desc_read.*`.
   - Suite (`tools/shaderc`, `make test`): 15 cases compiled, 16 refused; `blob_test --any`
     checks v3 / v4 blobs (TABLE32 window, every header bit flip).
   - Review (2026-11-05): `make radv-cmp` (`tools/shaderc/radv_cmp.py`) now compares every
     resource case with RADV (instructions, modifiers, memory offsets): `desc_read`,
     `res_ssbo`, `res_length`, `res_layout` (arrays, UBOs, both alignments) and `res_fs` (pixel
     shader) all equal. It found two things the D3 check had missed: `aco_probe --set0` could
     not parse arrays (`texturex2`), so `res_layout` had never been compared; and shaderc lacked
     RADV's `nir_opt_16bit_tex_image` (radv_pipeline.c, GFX9+), so constant texture coordinates
     were 32-bit instead of RADV's A16. Both fixed (only `res_layout`'s gold changed). Also
     fixed: `asb_pack.py` had lost its "user table covers every user SGPR" check (moved into
     dead code by the v4 edit; the SDK loader still refused such blobs).
   - Fidelity fix found on the way: RADV sets `cs.uses_full_subgroups` for compute whose
     workgroup size is a multiple of 64 (ACO then assumes EXEC = all ones at entry). shaderc
     does too now, which changed `tests/perf/aco/lds_aco*.bin` and two golds; the phase 4 LDS plan
     (`tests/plans/perf-lds.tests`) has to run on the board again.
4. **D4, on the board** (done, 2026-11-05, run `20261105-065934-phase3`, 9/9 PASS):
   `desc_read_test` runs `desc_read.asb` (D3's shader, code = RADV's). The game side is the
   PS5 model in full: descriptors built on the CPU (`ariel_desc_buffer/image/sampler`), written
   into a table in a va32 VRAM heap at the blob's offsets (`ariel_table_put_*`), the table's
   address in the argument block (TABLE32 -> s0). Texture: RGBA8 UNORM, linear, in an ordinary
   VRAM heap with the descriptor's row pitch, the padding filled with a marker; nearest sampler,
   clamp to edge; each thread samples one texel's center and stores packUnorm4x8 (exact for
   UNORM8), so every output must equal its texel's 32 bits.
   - **Bit-exact** at 256x256, 1000x600 (pitch 4096 B > row), 4096x2, 13x7 and 1x1 (partial
     workgroups), and 2048x2048 x 10 repetitions (4,194,304 texels each); guard intact, no
     kernel messages. So D1's descriptors, D2's table / TABLE32 / va32 window and D3's code
     all hold on the hardware, and the GFX10 linear pitch rule is the one the sampler uses.
   - Controls, each seen: no dispatch (every texel wrong); the argument block pointing at a
     second, valid table whose texture is the complement (every texel wrong: the shader reads
     the table it is given, not a cached one).
   - Observed, not assumed (`short-buffer`, NUM_RECORDS = half the output): the stores inside
     it all right; **every store at or past NUM_RECORDS dropped** (65,536 of 65,536 kept the
     fill, the boundary exactly at byte 131,072), no fault, no kernel message. That is the
     raw-buffer bounds check (OOB_SELECT RAW) doing what the descriptor says.
   - The CPU writes textures and tables through write-combined VRAM mappings; the test fences
     (`__atomic_thread_fence`) before submitting, and the frame's ACQUIRE_MEM invalidates the
     scalar / vector caches, so the GPU sees them.

**Step 2 is done**: shaders read memory through descriptors the game writes, as on the PS5.

## Step 3: depth (option A of `sdk/PROPOSAL-depth.md`, approved 2026-11-05)

PS5 model: a depth target object (GNM `DepthRenderTarget`) described once, which reports the
size and alignment to allocate and carries its registers, and a small depth-test state object
(`DepthStencilControl`); both bound with one call. No HTILE yet (it comes back as its own step;
RADV's HTILE reference `radv_ref/tri_depth_htile_*` is kept), no stencil.

Settled from the sources (proposal, "Facts"): **GFX10 depth is never linear** (addrlib allows
only the Z swizzle modes for depth; RADV uses `64KB_Z_X`, `SW_MODE` 24). One level is a grid of
64 KiB blocks, 128x128 px at 4 B (D32) and 256x128 px at 2 B (D16); the CPU cannot locate pixel
(x, y) in it. Without HTILE, RADV's state for the triangle + depth differs from the no-depth one
in 18 registers and no packet (no flush, no clear).

1. **Reference** (`tools/radv_draw_ref --depth d32|d16`, `RADV_DEBUG=nohiz`): `radv_ref/tri_depth*`
   and `tri_depth_sizes.txt` (size / alignment at five sizes), recorded with `tri_z.vert`
   (`tri.vert` + one z per triangle; code = RADV's minus the base-vertex add of our ABI).
2. **SDK** (`draw.h`): `ariel_depth_target_layout/_init`, `ariel_cmd_set_depth_target` (NULL =
   RADV's null state), `ariel_depth_control_init` + `ariel_cmd_set_depth_control`,
   `ariel_cmd_clear_depth_target` (CP DMA fill: a uniform value does not depend on the swizzle).
   `draw_ib_test`: **D32 and D16 = RADV** (966 registers equal, the same 30 expected differences, 0
   unexpected); controls seen (ZFUNC, writes, SW_MODE linear, DEPTH_COMPRESS_DISABLE, write base,
   size, no depth target, no depth control, D16 against D32); NULL after a target leaves exactly
   the 11 surface registers RADV's null state also leaves (inert with `Z_INVALID`); layout = RADV's
   at 10 sizes.
3. **Board** (run `20261105-080312-phase3`, plan `tests/plans/graphics.tests`, 35/35 with the step 1 / 2
   tests as regression): `tri_depth_test` draws A (near, z 0.25) and then B (far, z 0.75)
   overlapping it. Color checked per pixel against a CPU simulation of the depth test (160 pixels
   in the 1/32 px edge bands not judged); the depth surface by a **value histogram** over the whole
   surface, which needs no layout. Results: 2560x1080 and 1000x600, D32 and D16, every judged pixel
   right (B loses the overlap), histogram within bounds with **no foreign value**, padding inside
   the blocks and three guards intact, direct read = GPU copy, 10 iterations in a row.
   Variants, each = its simulation: GREATER against a 0 clear (B wins), clear 0.5 (B rejected
   everywhere), writes off and test off (B wins the overlap, depth untouched), D16 with clear 0.5.
   Controls, each seen for its reason: GPU test off / writes off (B's color in the overlap),
   GREATER (nothing drawn), clear 0.5 (B missing), depth fill left out (foreign depth values).
   Observed, not assumed: for flat triangles D32 stores z exactly (0x3e800000, 0x3f400000), D16
   stores round(z * 65535) (0.25 -> 0x4000, 0.75 -> 0xbfff); the edge-band pixels resolved so that
   z_A's count is exactly the triangle's area (345 600). Not run: a depth test with no depth target
   bound (`Z_INVALID` + `Z_ENABLE`), a state RADV never emits.

**Step 3 is done**: depth works as a game uses it. Per-pixel depth readback comes with the next
step (texture + sampler in the PS: the depth surface read as a texture, as games do).
