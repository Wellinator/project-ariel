# Board facts: observed hardware behaviour: memory and caches, surfaces, rasterizer, color and depth

Part of [Board facts](../BOARD-FACTS.md), the index of what was measured and observed on the BC-250.

## Observed hardware behaviour

Memory and caches

- **A process reads its own amdgpu BO mappings through /proc/self/mem, not process_vm_readv**
  (2026-12-09, `20261209-120619-system`, `system/test_direct.c`, ArielOS kernel 6.18.62): a label in
  a GTT and in a VRAM BO mapping of direct memory read back their values with pread on
  /proc/self/mem; process_vm_readv of the same mapping failed with errno 14 (EFAULT; the mapping is
  VM_IO | VM_PFNMAP, which mm/gup.c check_vma_flags refuses); after the munmap the pread gave EIO.
  Why: the stop reports' label reads (`system/libs/mem_peek.h`).
- **The CPU sees GPU writes to cached GTT only after an explicit L2 write-back**
  (`RELEASE_MEM`); a control run without it reads stale data (`20261104-131011-phase1`).
- **A flushing timestamp shifts, it does not add** (2026-11-06, `20261106-102423-phase4-ts`): a
  dispatch timed by RADV's `COPY_DATA` top / `BOTTOM_OF_PIPE_TS` bottom pair and, in the same
  IB around it, by `CACHE_FLUSH_AND_INV_TS` + GL2 write-back pairs gives the same interval
  (0.00 us p50 difference, ratio 1.000000 at 9.17 ms). The CP reaches the top `COPY_DATA`
  0.84-2.64 us before the preceding flushing event retires, and the closing flushing event
  retires 0.40-2.60 us after the bottom one; both delays grow with the bytes the flush writes
  back (two sizes seen: about 70-90 KiB, about 1 MiB; not isolated). Counter values step by 40 ns.
- **The CP reaches the next frame's top before the previous frame's bottom** (2026-11-06,
  `20261106-113452-phase4-cubes`, two `ariel_ring` frames in flight): with one instanced draw per
  frame, frame k+1's `COPY_DATA` top timestamp came before frame k's `BOTTOM_OF_PIPE_TS` in 286 to
  290 of 299 frame pairs (the ring's fence `RELEASE_MEM` does not stall the CP), so top to bottom
  overstates such a frame (279.1 us against a 170.9 us period at 16,384 cubes). With 4096 or more
  draws per frame it happened in 0 of 299. A workload's GPU number is the period, bottom to bottom.
- **The cubes on screen, 2560x1080** (`20261116-115850-phase4-kms`, `cubes_kms`, clock auto: seen,
  not judged; one frame in flight, GPU top to bottom p50): the frame without the draws (no-draw:
  the 11 MB color fill, the depth clear, the state) 716.4 us; one instanced draw of 4096 / 16,384
  / 32,768 cubes 749.1 / 830.2 / 940.6 us, so the cubes add 33 / 114 / 224 us (about 6.8 ns a cube,
  393,216 triangles in 0.22 ms at 32,768). 16,384 draws of one: 1088.9 us on the GPU (+259 us,
  about 16 ns a draw over the instanced frame) and 983.5 us on the CPU to record and submit
  (against 77.4 us). Every run flipped at the mode's 60 Hz, edge at most 47 C.
- **The cubes workload's frame floor is about 170 us** (same run, clock auto, 1000x600 R8G8B8A8 +
  D32): the period of one instanced draw is 170.2-170.9 us p50 for 256, 1024, 4096 and 16,384
  cubes alike, so the 196,608 triangles of the largest grid hide under a fixed cost: **the two CP
  DMA fills at the start of the frame** (`20261106-115538-phase4-cubes-floor`, `cubes --phase-ts`:
  a `COPY_DATA` timestamp after each fill, which ends with `CP_SYNC`): the color fill (2,457,600
  bytes) p50 79.3 / 77.2 us, the depth clear (2,621,440 bytes) 82.0 / 82.0 us, about 31-32 GB/s
  each, then 35.4 us for the state, the one draw and the pipe's end (181.2 us with 4096 draws).
  **The fill rate follows the GPU's clock state**: in the same plan, unlocked, the one-draw
  periods fall in two clusters a factor 2 apart (80-100 us and 160-180 us, every in-flight case),
  so the fills run at about 64 GB/s in the fast state. 31 GB/s at 1 GHz is about 31 bytes per
  clock. Corrected: this file said the floor did not follow the clock, from a locked run and an
  unlocked one whose light cases had both stayed in the slow state.
- **One SDK draw costs about 43 GPU clocks** (2026-11-06, `20261106-114625-phase4-cubes-1000`,
  locked at 1000 MHz, the calibration within 1 % of R before and after): N draws of one cube
  (SET_SH_REG start instance, VGT_PRIMITIVE_TYPE, VGT_GS_OUT_PRIM_TYPE, DRAW_INDEX_2: 15 dwords
  each) take 41.0 / 43.3 / 44.0 ns per draw above one instanced draw at N = 1024 / 4096 / 16,384
  (period p50: 212.6 / 348.2 / 891.2 us against 170.6 / 170.8 / 171.1 us); a line through
  1024 and 16,384 gives 44.2 ns per draw. At N = 256 (32.2 ns) part of the draws hides under
  the floor. CPU recording: 12.5 / 16.2 / 16.6 ns per draw. How much of the 43 clocks the two
  primitive registers written before every draw cost is not measured.
- **The auto clock changes state inside one run** (`20261106-113452-phase4-cubes`): the same
  cases unlocked showed two clusters a factor 2 apart in the per-frame CSVs (draws-16384: 219
  frames at 425-450 us, 46 at 875-900 us; locked, 252 of 299 periods at 875-900 us), so an
  unlocked p50 picks whichever state held most frames (17.0 ns per draw at 16,384 there).
- **The Steam session takes the GPU every refresh** (2026-11-06): the cubes' frame-period spikes
  (p99 0.5-2.1 ms against p50s of 0.17-0.89 ms, locked too) are the GPU idle before a frame's top
  (93 of 94 in `20261106-114625-phase4-cubes-1000`, the frame itself not longer, the CPU's submit
  on time), in bursts **every 16.6 ms** (16.56-16.74 ms apart, a few 17.46) of **1.26-1.43 ms**
  each, i.e. about 8 % of the GPU. More frames in flight do not hide them: 1, 2, 3 and 4 in flight
  gave the same bursts (`20261106-115538-phase4-cubes-floor`, idle before a top at most 777-788 us
  per gap). The session's clients use the gfx engine (`/proc/<pid>/fdinfo`, `drm-engine-gfx` over
  2 s, no sudo): two `steamwebhelper` 9.0 % and 8.5 %, `Xwayland` 2.3 % (also open: `steam`,
  `mangoapp`). **With the session stopped they are gone** (`20261106-120100-phase4-cubes-quiet`,
  1000 MHz locked): 0 spikes in 5 of 6 cases, 1 in the sixth (296.5 us once in 599), the period
  p99 within 1 us of the p50 (171.1 / 172.0 us, 891.0 / 891.4 us). The p50s did not move (43.3 and
  44.0 ns per draw again): measured p50s from gfx-ok plans hold, their p99s and maxima do not.
- **The CB's MAX blend and the opaque overdraw are exact over 64 layers** (2026-11-06,
  `20261106-121616-phase4-overdraw`): 1920x1080 R8G8B8A8, K full-screen triangles each in its own
  color (multiples of 2^-11), the last above the others: every one of the 2,073,600 pixels equal
  to the model's byte in every channel (not even the 1 LSB the rounding allowed), 1 to 64 layers,
  opaque and MAX ONE ONE. Unlocked, the layer rate varied with the clock state (opaque 64 layers
  p50 44.6 us per layer, p99 twice that): the numbers are the locked plan's.
- **Fill rate at 1000 MHz** (`20261106-124222-phase4-final`, the session stopped): a full-screen
  1920x1080 R8G8B8A8 layer costs 84.4 us opaque (24.6 pixels per clock, 98 GB/s written) and
  214.4 us with MAX blending (9.7 pixels per clock, 2.54 times), from the period's slope over
  16 -> 64 layers (4 -> 16 agrees within 0.6 % / 2.4 %). The measured frames reuse one target,
  so the next frame's fill overlaps the layers: the period is the number, not after-fill-to-bottom.
- **The ALU kernel locked: 1889.9 GFLOP/s at 1000 MHz** (same run, 100 repetitions, p50 18,180.4 us).
- **The VS form barely moves the frame**: one draw of 32,768 cubes takes 221.9 us with NGG 64 /
  CU mode (the PS5's), 216.6 us with NGG 128 / WGP mode (RADV's), 218.8 us with the legacy VS;
  4096 draws 348 us in all three (the CP bounds them).
- **2 audio periods hold under GPU load** (`20261106-125208-phase4-audio-load`): 0 underruns in
  30 s while overdraw max 64 ran; the CPU was not loaded. With the graphical session stopped the
  user cannot open the PCM node (`Permission denied`: the seat's ACL goes with the session).
- **The hottest load so far is the ALU kernel**: edge 64 C over 300 repetitions of 4096 x 4096
  (`20261106-121919-phase4-compute`), as in the clock's first runs; overdraw and cubes stayed at
  52-55 C.
- **The submit-to-start gap is about 24 us** (same run, one frame in flight): the GPU sits idle
  24.3 us p50 (19.0 .. 72.0) between a frame's bottom and the next frame's top, the CPU waiting for
  the fence, recording 560 dwords, submitting; the period is 216.0 us against 170.8 with 2 or 4
  frames in flight, where the gap is 0.
- The frame fence (`RELEASE_MEM CACHE_FLUSH_AND_INV_TS` + GL2 write-back) is enough for the CPU
  to see what the color buffer wrote (`20261104-212500-phase3`).
- The frame fence plus the next frame's `ACQUIRE_MEM` are enough between depth-buffer writes
  and texture reads of the same surface in a later submission (`20261105-091728-phase3`). The
  same-submission barrier has not been needed or tested.
- CPU writes to textures and tables go through write-combined VRAM mappings: fence on the CPU
  before the submit.
- `LDS_SIZE` is what the hardware allocates: under-allocated, every thread is wrong, with no
  fault and no hang (`20261104-191542-phase4-lds`).
- Raw buffer bounds: **every store at or past `NUM_RECORDS` is dropped**, the boundary exact,
  no fault, no kernel message (`20261105-065934-phase3`).
- Structured vertex buffer bounds (`OOB_SELECT` 1): with `NUM_RECORDS` 12 the faces whose
  vertices are 12..23 vanish entirely (every judged pixel of -Y, +Z, -Z wrong) and the faces of
  vertices 0..11 are untouched: a fetch at index >= `NUM_RECORDS` returns 0 per vertex, no fault
  (`20261105-110202-phase3`, `cube-ctl-records12`).

Surfaces

- **Linear color surfaces have no free pitch on GFX10**: width aligned to 64 pixels at 4 B/px
  (256 bytes). The color buffer, the sampler and the scanout all use it (10240 B at 2560 px,
  4096 B at 1000 px).
- **Depth is never linear on GFX10**: `64KB_Z_X` (`SW_MODE` 24), 64 KiB blocks of 128x128 px
  (D32) or 256x128 px (D16). The CPU cannot locate pixel (x, y); a uniform fill does not depend
  on the layout (`20261105-080312-phase3`).
- Read through a linear descriptor, a depth surface gives 27.6 % wrong pixels at 2560x1080
  while color and the value histogram stay right (`20261105-091728-phase3`).
- **Tiled textures: the texture unit reads addrlib's per-element layout**
  (`ac_surface_addr_from_coord()`, what `tools/texc` writes), run
  `20261105-173200-phase3-atxprobe` (`tex_test --atx`, level 0 at `textureLod(uv, 0)`, nearest,
  every pixel inside the scissor bit-exact, 2 iterations each). Right in every pixel: RGBA8 64x64 /
  7 levels in `SW_4KB_D_X` (22), R8 256x256 / 9 in `SW_64KB_R_X` (27), R8G8 300x7 / 4 in 22, an R8G8
  linear chain, and **R8G8 256x256 in 27**. The same R8G8 chain with the bytes of RADV's host image
  copy (addrlib `CopyMemToSurface`, `RADV_EXPERIMENTAL=hic`, Mesa 26.2.6 and 26.2.4) gives 72 390
  of 145 161 pixels wrong: **RADV's host image copy is wrong on GFX10 for R8G8 in
  `SW_64KB_R_X`** (2-byte elements; it agrees with texc in the other 41 of 45 checked chains).
  Controls seen: `SW_MODE` 0 on tiled data (R8 in 27: 144 609 wrong; R8G8 in 27; RGBA8 in 22: all
  8 649), the complement texture, a LINEAR sampler. Only level 0 was judged; no kernel message.
- **Mip levels: every level checked is where addrlib puts it, at its rounded-down size**
  (run `20261105-174523-phase3`, 38 cases, `tex_test --atx --level` / `--implicit`). Levels 0-5 of
  an odd 250x150 chain in `SW_4KB_D_X` and linear, levels of R8 256x256 in `SW_64KB_R_X` inside and
  outside the mip tail, RGBA8 64x64 in 22: bit-exact. Level 2 of 250x150 is addressed as 62x37,
  `max(1, dim >> L)`, not addrlib's reserved 63x38. The sampler's `MIN_LOD` / `MAX_LOD` clamp and the
  descriptor's `BASE_LEVEL` give the same level; `LAST_LEVEL` clamps. The implicit LOD of
  `texture()` with a derivative of exactly 2^k texels per pixel picks level k at its texel centers
  (k = 0..5), bit-exact with mip NEAREST.

Rasterizer, color and depth values

- Edges (observed, not claimed as a rule): pixel centers exactly on the top edge are drawn, on
  the left diagonal drawn, on the right diagonal not, as a top-left rule gives.
- **The color buffer converts FP16 to UNORM8 by round-to-nearest** (99.998 % of 6.9 M channels;
  truncation matches 50 %) (`20261105-090657-phase3`).
- **`FLAT_SHADE` puts the provoking vertex's value in P0, and zero in P10 and P20.** With the
  first vertex provoking, dropping `FLAT_SHADE` changes no pixel; the control needs a last
  provoking vertex. The slots (2026-11-15, `uv-slots-first` / `-last`, `uv-p10-first` / `-last`,
  `20261115-164455-phase3`, `20261115-164137-phase3`; `tests/graphics/kill/tri_uv_slots_fs.s` writes
  0.5 + 0.25 x slot): with v0 provoking (P10.x, P0.x, P20.y, P20.x) = (128, 191, 128, 128), with
  v2 provoking (128, 128, 128, 128), on every inside pixel; `v_interp_mov_f32 ... p10` of the
  flat pair gives (0, 0) in both (345,560 of 345,560 pixels), `p0` the provoking value (exact).
  The raw-vertex model (P20.y = v2's 1) and the delta model (P10.x = -1, 64) are both out.
  Consequence for title H: its interface pixel shader reads every flat input, its instance
  colours and the alpha its kill tests among them, with `p10`, so on this chip it gets 0,
  kills every pixel and exports null (its row in the milestone table).
- **The other kinds of input read through the same slots** (2026-12-09, `tri_uv_test --input-kind`
  on SPI_PS_INPUT_CNTL_1, the same shader and channels; runs `20261209-224854-graphics` (passthrough),
  `-224921-` (passthrough, v2 provoking), `-224941-` (smooth), `-225002-` (default1), `-225020-`
  (default3)). Each run printed the same value on all 8 sampled inside pixels, and its count shows
  every one of the 345,560 inside pixels off the flat model in B/A. The values:
  - **Passthrough** (0x421: FLAT_SHADE with OFFSET's bit 5): (128, 191, 191, 128). So P0, P10 and P20
    hold the raw v0, v1 and v2, as Mesa ACO assumes for RADV's explicit inputs. The values are the
    same with v2 provoking: the vertex order does not follow the provoking vertex.
  - **Smooth** (0x001): (64, 191, 191, 64). So P10 = v1 - v0, P20 = v2 - v0, P0 = v0 (the ISA's delta
    model).
  - **Default** (OFFSET 0x20, FLAT_SHADE 0):
    - DEFAULT_VAL 1, (0,0,0,1): (128, 128, 128, 128).
    - DEFAULT_VAL 3, (1,1,1,1): (128, 191, 128, 128).
    So the constant is in P0, and P10 and P20 are zero. Parameter 1 is not read: default1 would
    show its 191.
  Consequence: only true flat (bits & 0x420 == 0x400) zeroes P10 / P20. A passthrough read with P10
  gets v1 here as it does on the console, so the flat slot must not rewrite it
  (`sdk/PROPOSAL-flat-slot-amendment1.md`).
- For flat triangles D32 stores z exactly; D16 stores round(z * 65535) (0.25 gives 0x4000,
  0.75 gives 0xbfff). Sampled as a texture, D16 returns exactly word / 65535.0f.
- Texture sampling at texel centers with a nearest sampler is bit-exact for RGBA8
  (`20261105-065934-phase3`, `20261105-091202-phase3`).
- **The cube (Phase 3 step 5c): perspective-correct, nearest, bit-exact** on every pixel at least
  1/32 px from a projected edge or checker line (214 k cube pixels at 2560x1080, 66 k at
  1000x600, 0 wrong; 245 edge + 332 checker pixels not judged). Depth through `PERSP` / the DB:
  largest error 2.0e-6 (2560x1080) and 3.8e-6 (1000x600) against the double-precision plane of
  z / w; the bound used is |grad z| / 32 + 2^-20 (3.7e-5 / 6.6e-5). The error matches vertex
  snapping, not FP32: |grad z| (at most 1.2e-3 / px) times 1/512 px is 2.3e-6
  (`20261105-110202-phase3`). Consistent with a 1/256 px subpixel grid; not a measured rule.
- The base vertex is not applied by the hardware: with the vertices 24 slots later, writing the
  `VERTEX_OFFSET` SGPR 24 gives the same image and writing 0 gives nothing (`cube-vo24`,
  `cube-ctl-no-vo`). `DRAW_INDEX_2` with 16- and 32-bit `VGT_INDEX_TYPE` and back / front culling
  through `PA_SU_SC_MODE_CNTL` behave as RADV's state says (`cube-u32`, `cube-ctl-cull-front`).
- The PS5's `INDEX_TYPE` packet (0x2A, header 0xC0002A00, body 0 / 1), which RADV uses only on
  GFX6-8, sets the index size on this GFX10 CP. A 16 -> 32 override draws the cube right. A
  32 -> 16 override gives the same wrong image, pixel for pixel, as the 16-bit register write
  (`20261105-123435-phase3-idxtype`). With the SDK emitting the packet for every indexed draw,
  the whole plan gives the same numbers as with the register (`20261105-131737-phase3`, 74/74).
- The cube into a B8G8R8A8_UNORM target (step 5d's byte order) stores each texel as bytes B, G, R,
  A, bit-exact, at 55 poses of `cube_kms`'s rotation (one, two and three faces, two faces near
  edge-on), 0 wrong; depth's largest error stays 4 to 6 % of its bound at every pose, about
  1/600 px of |grad z| (`20261105-114609-phase3`, `cube-bgra*`, control `cube-ctl-rgba-ref`).
