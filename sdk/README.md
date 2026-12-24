# Ariel SDK

A small C library (`build/libariel.a`) that grows phase by phase. It talks to
the GPU through libdrm_amdgpu and hand-built PM4, with no Vulkan in between.

| Header | What it gives you | Since |
|---|---|---|
| `ariel/pm4.h` | PM4 packet macros with cited sources, `ariel_pm4_fill()` (DMA_DATA), `ariel_pm4_pad()` | Phase 0/1 |
| `ariel/device.h` | open the GPU, query it, one context, `ariel_submit_gfx()`, `ariel_wait_gfx()` | Phase 1 |
| `ariel/heap.h` | fixed heaps (VRAM, GTT upload, GTT readback) with a linear sub-allocator | Phase 1 |
| `ariel/cmdbuf.h` | PM4 recorder into heap memory, `RELEASE_MEM` (signal, timestamp), `ACQUIRE_MEM`, CP DMA fill/copy; `ariel_cmd_write_timestamp()` top / bottom of pipe = RADV's `vkCmdWriteTimestamp2` words (Phase 4) | Phase 1 |
| `ariel/ring.h` | submission ring: N frames in flight, per-slot commands + scratch + user fence | Phase 1 |
| `ariel/display.h` | KMS scanout buffers registered once, vblank-synchronized flips with flip events | Phase 1 |
| `ariel/compute.h` | load precompiled compute code into a heap, full compute state + `DISPATCH_DIRECT` | Phase 2 |
| `ariel/shader.h` | `.asb` shader blobs: parse, check (CRCs, limits, RSRC recomputed), load | Phase 2 |
| `ariel/gfx.h` | graphics shader stages (the NGG vertex stage, the default since 2026-11-05; the legacy VS; the PS): `.asb` v3 rules, RSRC1/2 per stage; the vertex layout a VS was compiled for (`.asb` v5) | Phase 3 |
| `ariel/draw.h` | draws, GNM style: default state (`CLEAR_STATE` + preamble), VS / PS / color target / depth target / depth control / primitive setup objects, the VS-output to PS-input table, viewport, scissor, `DRAW_INDEX_AUTO`; since step 5 the vertex buffer table, the vertex offset, the index size (the PS5's `INDEX_TYPE` packet, 0x2A) and `DRAW_INDEX_2`; checked against RADV's IB | Phase 3 |
| `ariel/desc.h` | resource descriptors the game writes (buffer V#, vertex buffer V#, image T#, sampler S#, a depth target as a texture) and resource tables; equal to RADV's bit for bit (the vertex V#: field by field against RADV's source) | Phase 3 |
| `ariel/pad.h` | gamepad state in the PS5's pad model (`scePadReadState` / `scePadRead` shape, the PS5's button bits), translated from `evdev` by a per-driver table (`xpad`, `playstation` for the DualSense / DualShock 4 with the touch pad's click from its Touchpad node); a pad of any other driver only when SDL's controller database (`/usr/share/arielos/pads/gamecontrollerdb.txt`: the image ships only its Linux USB lines, so a Bluetooth pad of no table is refused) lists its USB id, matched and numbered by SDL's own rules (`ariel_pad_sdl_*`), else refused as "no mapping for its USB id"; Home (and a Sony pad's Create) kept as the system's buttons; `ariel_pad_get_device()` names the device for the system (vendor, product, driver, the SDL entry's name) | Phase 7 (`PROPOSAL-input.md`, `PROPOSAL-pad-family.md`, `PROPOSAL-sony-pads.md`, `PROPOSAL-sdl-pads.md`) |
| `ariel/texture.h` | `.atx` texture blobs written offline by `tools/texc` (the whole mip chain in the hardware's layout, as the PS5's pre-tiled assets): parse and check, fill an image info for `ariel_desc_image()`; the SDK never tiles | after Phase 3 (`PROPOSAL-mips-tiling.md`) |

How each call maps to the PS5 model, and where the SDK deliberately differs:
[`docs/PS5-ALIGNMENT.md`](../docs/PS5-ALIGNMENT.md). API changes are proposed first
(`PROPOSAL-*.md` in this folder; decisions in [`docs/DECISIONS.md`](../docs/DECISIONS.md)).

## Fixed heaps: the console memory model

Memory is reserved **once** at startup; after that, allocation is pointer
arithmetic. Each heap is one BO, one GPU VA mapping and one CPU mapping, so every
sub-allocation has a known GPU address and CPU pointer with no kernel call.

```c
struct ariel_device dev;
struct ariel_heap vram, upload;
ariel_device_open(&dev, NULL, true);
ariel_heap_create(&dev, &vram,   "vram",   ARIEL_HEAP_VRAM,       256 << 20, true);
ariel_heap_create(&dev, &upload, "upload", ARIEL_HEAP_GTT_UPLOAD,  32 << 20, true);

uint64_t frame = ariel_heap_mark(&upload);      /* per-frame scope */
struct ariel_alloc ib;
ariel_heap_alloc(&upload, 4096, 256, &ib);      /* ib.va for the GPU, ib.cpu for the CPU */
/* ... write PM4 into ib.cpu, ariel_submit_gfx(&dev, ib.va, n, NULL, &seq) ... */
ariel_heap_release_to(&upload, frame);          /* after the frame's fence */
```

With `always_valid = true` the heaps are `VM_ALWAYS_VALID`: always resident, and
submissions carry **no BO list**.

**The address rule.** A GPU address is passed to the SDK as the heap gave it, never reshaped:
it is canonical, 48 bits sign-extended to 64 (`ariel_va_canonical()` in `ariel/heap.h`). A
va32 heap (`ariel_heap_create_va32()`) is at `0xffff8000_xxxxxxxx`, the other heaps are low
(`0x1_xxxxxxxx` on the board), and the kernel maps nothing in between (its VA hole,
`0x0000_8000_0000_0000` to `0xffff_8000_0000_0000`). The descriptor encoders (`ariel_desc_buffer()`,
`ariel_desc_vertex_buffer()`, `ariel_desc_image()`, `ariel_desc_image_from_depth()`), the
color and depth target inits and `ariel_cmd_draw_index()` take that form and encode its low
48 bits, the words RADV writes for the same address; any other value is refused ("address
0x... is not a canonical 48-bit GPU address"), where RADV would mask it into another address
(`PROPOSAL-canonical-va.md`). `tests/graphics/desc_test` and `tests/graphics/draw_ib_test` check it with
RADV's own addresses, which are canonical high ones. Shader code addresses are not checked
yet (their register field is masked, as RADV does).

### Measured on the BC-250 (run `20261104-130302-phase1`)

| What | Result |
|---|---|
| Kernel BO create + VA map (64 KiB) | 18–45 µs each |
| Heap sub-allocation | ~14 ns each (≈ 1,300–3,200× cheaper) |
| Creating 3 heaps (320 MiB) | 7–9 ms, once at startup |
| CPU read, VRAM | ~27 MB/s: never read VRAM from the CPU in a frame |
| CPU read, cached GTT | 5.3–6.5 GB/s: use the readback heap |
| Cached GTT coherency | GPU writes visible to the CPU after the fence |
| Submit with no BO list (always-valid heaps) | works; same IB, same results |

## Command recorder and explicit synchronization

```c
struct ariel_cmdbuf cb;
ariel_cmd_begin(&cb, &ib);                      /* ib: an upload-heap allocation */
ariel_cmd_fill(&cb, dst.va, bytes, value, true);
ariel_cmd_signal(&cb, fence.va, frame_id);      /* L2 write-back, then write the fence word */
ariel_cmd_write_timestamp(&cb, ts.va, ARIEL_TS_BOTTOM_OF_PIPE); /* 64-bit GPU counter; ariel_gpu_ticks_to_ns() */
int ndw = ariel_cmd_end(&cb, dev.ib_pad_dw);    /* -1 if anything overflowed */
```

`ariel_cmd_signal()` is a **user-space fence**: the CPU polls a word in the
readback heap instead of asking the kernel. It uses the same event and cache
actions as the kernel's own fence (`gfx_v10_0_ring_emit_fence()`).

### Measured on the BC-250 (runs `20261104-130920-phase1`, `20261104-131011-phase1`)

| What | Result |
|---|---|
| User fence seen by the CPU | 37–52 µs after submit, while the kernel fence was still pending |
| Data at user-fence time, with our flush | correct in VRAM and cached GTT |
| Control: no flush and no `ACQUIRE_MEM` | **cached GTT: 16,384 of 16,384 dwords stale**; VRAM correct on that run |
| GPU timestamps (100 MHz counter) | 384 MiB CP DMA fill = 12.54 ms on the GPU = **32.1 GB/s** |
| Recorder overflow | refused cleanly; canary after the buffer intact |

**Rule for the SDK:** every result the CPU reads (fences, timestamps, query
data) must be followed by a `RELEASE_MEM` with L2 write-back. Without it, GPU
writes to system memory stay in L2 and the CPU reads stale data.

## Submission ring: frames in flight

```c
struct ariel_ring ring;
ariel_ring_init(&ring, &dev, &upload, &readback, 2, 64 << 10, NULL);   /* 2 frames in flight */
for (;;) {
	struct ariel_frame fr;
	ariel_ring_begin(&ring, &fr, timeout);    /* waits only if the slot is still in flight */
	struct ariel_alloc consts;
	ariel_frame_alloc(&fr, 256, 256, &consts); /* CPU data for this frame */
	/* ... record into fr.cb ... */
	ariel_ring_submit(&ring, &fr);            /* appends the slot's fence and submits */
}
ariel_ring_drain(&ring, timeout);
```

The CPU may only overwrite a slot after that slot's fence is reached; each frame
starts with `ACQUIRE_MEM` so the GPU does not reuse stale L2 copies of the slot.

### Measured on the BC-250 (run `20261104-131713-phase1`, 600 frames, 4 MiB GPU fill each)

| Frames in flight | GPU busy | Idle gaps (total / max) | CPU record+submit p50 / p99 | Wall clock |
|---|---|---|---|---|
| 1 | 82.9% | 16.3 ms / 89.8 µs | 6.2 / 14.6 µs | 95.7 ms |
| 2 | 94.2% | 4.7 ms / 8.4 µs | 6.2 / 15.8 µs | 81.4 ms |
| 3 | 93.8% | 4.5 ms / 8.5 µs | 8.1 / 12.0 µs | 71.7 ms |

- Every frame carried its own CPU data through the ring (600/600) with 1, 2 and 3
  frames in flight. The `--unsafe` control (no waiting) corrupted 598 of 600
  frames, so the check does detect the race.
- With 2+ frames in flight the GPU no longer waits for the CPU (max gap ~8 µs,
  roughly the cost of the per-frame `ACQUIRE_MEM` + fence).
- **Settled 2026-11-04** (`tests/perf/README/alu-aco-llvm.md`): the same 4 MiB fill took
  either ~132 µs or ~66 µs because the board's governor picks 1 or 2 GHz; with
  the clock locked at 2000 MHz every frame is in the fast state (66.3-66.9 µs).

## Display: registered scanout buffers and flips on vblank

The PS5 VideoOut model: a fixed set of display buffers is registered once, the
game renders into one that is not on screen, and flips at the next vblank.

```c
struct ariel_display ds;
ariel_device_open(&dev, NULL, false);             /* primary node: needs DRM master */
ariel_display_open(&ds, &dev);                    /* connector, CRTC, preferred mode */
ariel_display_place(&ds, 1920, 1080);             /* optional: smaller buffers placed in that mode */
ariel_display_buffers(&ds, 3, NULL);              /* 3 scanout buffers + framebuffers, once */
ariel_display_bo_list(&ds, NULL, 0, &list);       /* persistent BO list for the ring */
ariel_display_modeset(&ds, 0);
for (;;) {
	int b = ariel_display_acquire(&ds, 1000);     /* not on screen, not queued */
	/* ... a ring frame renders into ds.fb[b].mem.va ... */
	ariel_ring_submit(&ring, &fr);
	ariel_ring_wait_frame(&ring, &fr, timeout);   /* explicit sync: all writes in memory */
	ariel_display_flip(&ds, b, frame, 1000);      /* next vblank; event reports seq + time */
}
```

A placed display can also carry the system's overlay plane (`sdk/PROPOSAL-overlay-plane.md`):
`ariel_display_overlay(&ds, w, h)` makes two small linear ARGB8888 buffers on the CRTC's DRM
overlay plane; the system draws into `ariel_display_overlay_back()` (premultiplied alpha) and
`ariel_display_overlay_show(&ds, true, x, y)` puts it on the next flip, or
`ariel_display_overlay_commit()` commits it alone. The title's frame is never touched
(`ariel-run --fps` draws its frame-rate counter this way). `ariel_display_overlay_front()` gives
the buffer being shown: drawn into while the plane is on, a change reaches the screen with no
commit at all (a row written during its scanout may show half old for one refresh). The launcher
draws over a leased title this way, because its commits beside the title's flips cost the title
frames and lose title B's flip events (`sdk/PROPOSAL-home-menu-over-title.md`, "Step 3's answer").

The monitor can go away and come back (`sdk/PROPOSAL-display-hotplug.md`):
`ariel_display_connected()` reads the connector's cached state (no probe),
`ariel_display_hotplug_fd()` opens a kernel uevent socket and `ariel_display_hotplug_read()`
says whether a hotplug of this card came. They only report; the system decides (the flip worker
in `system/libs/videoout.c` puts a title's flips on the vblank clock while the screen is away and
shows its latest buffer by a modeset when it returns).

`ariel_display_flip()`'s `timeout_ms` bounds the whole call: the wait for the previous flip's
event and the retries while the kernel answers `EBUSY`; a flip still refused at the deadline
answers `-EBUSY`, which the flip worker takes as the screen away
(`sdk/PROPOSAL-display-flip-bound.md`). A modeset or flip refused for any other reason is a stop,
unless the display's DRM lease holds no object: the launcher's Close title revokes the lease
before `SIGTERM`, and a revocation empties the lessee's set (linux `drm_lease.c`
`_drm_lease_revoke()`), which `DRM_IOCTL_MODE_GET_LEASE` lists (`drm_mode_get_lease_ioctl()`).
Then the flip worker takes the refusal (the atomic commit's `ENOENT`) as the screen away for good,
with no way back, the title's flips on the clock until the system ends it; the PS5's title never
sees its close either. `make -C sdk check` runs `sdk/test_display_flip`, a
board-free test of that deadline on a wrapped `drmModePageFlip`.

Flips are never `ASYNC`, so there is no tearing by construction. The CPU waits
for the frame's user fence before flipping and does not rely on the kernel's
implicit fences. Difference from the PS5: there the GPU can trigger the flip
itself at the end of the frame; here the CPU does it after the fence.

### Measured on the BC-250 (runs `20261104-133323-phase1-kms`, `20261104-134812-phase1-kms`)

DP-1 2560x1080, exact refresh 59.978 Hz (period 16.673 ms). Each frame: a CP DMA
fill of the 11 MB buffer plus 1,080 per-row fills for a moving bar.

| Test | Flips delivered | Missed vblanks | Interval p50 / p99 / max | Frame ready -> on screen p50 / p99 |
|---|---|---|---|---|
| triple, 60 s | 3600 / 3600 (100% of vblanks) | 0 | 16.673 / 16.673 / 16.677 ms | 32.59 / 32.68 ms |
| double, 60 s | 3600 / 3600 (100% of vblanks) | 0 | 16.673 / 16.674 / 16.680 ms | 15.99 / 16.11 ms |
| triple, always-valid heap scanout, no BO list, 15 s | 901 / 901 | 0 | 16.673 / 16.673 / 16.677 ms | 32.60 / 32.74 ms |
| control: 40 ms stall every 60 frames, 15 s | 887 (901 - 14) | **14 of 14 stalls seen** | max 33.35 ms | - |

- Flip-to-flip jitter stays within 7 us of the mode period (kernel vblank timestamps).
- Every frame passed a 17-pixel spot-check before its flip; `drmModeGetCrtc`
  showed one of our framebuffers at start, every 10 s and at the end.
- Zero heap allocations in the loop; no kernel memory calls.
- GPU time per frame: p50 492 us, p99 496 us. The CPU waits ~0.6 ms for the fence.
- Triple buffering costs exactly one frame of latency (32.6 ms vs 16.0 ms) and
  absorbs stalls: each 40 ms stall cost one vblank, not two.
- **Scanout from an always-valid heap works** on gfx1013 (framebuffers are
  offsets into one BO; KMS pins the whole BO), and submissions then need no BO
  list at all. Still experimental (15 s tested): the default stays one BO per
  buffer plus a persistent BO list.

## Compute: precompiled code, explicit state, DISPATCH_DIRECT

The PSSL model: a shader is a binary plus the register values that describe it.
The code is copied into a heap once; each dispatch writes every compute register
it depends on and fires `DISPATCH_DIRECT`. Nothing is compiled at run time.

```c
struct ariel_cs cs;
struct ariel_cs_desc desc = { .code = fill_code, .code_bytes = sizeof fill_code,
	.vgprs = 3, .user_sgprs = 3, .tgid_x = true, .block = { 64, 1, 1 } };
ariel_cs_load(&cs, &dev, &vram, &desc);               /* once: code + prefetch padding */
uint32_t user[3] = { (uint32_t)dst.va, (uint32_t)(dst.va >> 32), value };
ariel_cmd_dispatch(&fr.cb, &cs, user, groups, 1, 1);  /* -> s0..s2 in the shader */
ariel_cmd_cs_partial_flush(&fr.cb);
```

Every dispatch rewrites the CU masks, scratch, limits and start offsets: the GFX
ring is shared, and SH registers keep whatever the previous user left. Register
addresses and fields are cross-checked between Mesa `gfx10.json` and the
kernel's `gc_10_1_0_offset.h` (see the header for every source).

### Measured on the BC-250 (run `20261104-140648-phase2`)

First shader: `tests/compute/fill.s`, hand-written GFX10 ISA (6 instructions, one dword
store per thread, wave64), assembled offline with `llvm-mc -mcpu=gfx1013`.
Each timed interval starts and ends with an L2 write-back.

| Fill | Compute shader | CP DMA (`DMA_DATA`) |
|---|---|---|
| 1 KiB (4 workgroups) | 1.0 us | 0.5 us |
| 4 MiB, VRAM | 28.9 us = 145 GB/s | 135.2 us = 31.0 GB/s |
| 4 MiB, cached GTT | 28.8 us = 146 GB/s | 135.0 us = 31.1 GB/s |
| 64 MiB, VRAM | 392.0 us = **171 GB/s** | 2095 us = 32.0 GB/s |

- Correct in every iteration (full check of the first and last, samples of the
  others); the 64 KiB guard after the buffer never changed.
- Control (no dispatch): 3 of 3 iterations were caught as unwritten.
- The compute fill is **5.3x faster** than CP DMA at 64 MiB. VRAM and GTT run at
  the same speed: on this APU both are the same GDDR6.
- Measurement lesson: without the L2 write-back around the timestamps, the 4 MiB
  case read 169 GB/s; the write-back of earlier work landed outside the interval.

## Shader blobs (.asb)

The offline tool (`tools/asb_pack.py`) writes the code together with what the
hardware needs to know about it: target, wave size, VGPRs, user SGPRs,
workgroup size, workgroup-id enables and the RSRC1/2/3 values. The game loads
the blob as data and never compiles or patches code.

```c
char err[256];
ariel_cs_load_blob(&cs, &dev, &vram, blob, size, err, sizeof err);   /* parse + check + load */
```

What the loader refuses before anything reaches the GPU:

- a wrong magic, version, header size, stage or flag; a code range outside the blob;
- a code or header CRC-32 mismatch (the header has its own CRC because some fields,
  like the workgroup size, reach the hardware without passing through RSRC);
- RSRC1/2/3 that differ from the loader's own computation from the counts
  (the packer and the loader are two independent implementations). Since v2:
  resource fields must match the counts, RSRC1 mode bits (FLOAT_MODE,
  DX10_CLAMP, IEEE_MODE, WGP_MODE, MEM_ORDERED, FWD_PROGRESS) come from the blob,
  and any other bit is refused;
- a malformed user-SGPR table (v2): unknown kind, gap, arguments outside the
  block, a table that does not cover exactly the shader's user SGPRs;
- (v5, Phase 3 step 5) a vertex layout that breaks its rules (`ariel_vertex_layout_check()`:
  bindings dense and read, 32-bit-channel formats, dword offsets inside the stride, unique
  locations; bit 26 of an attribute dword = per instance, which needs a `START_INSTANCE` entry right
  after `VERTEX_OFFSET` and `(ES_)VGPR_COMP_CNT` 3), `VB_TABLE32` / `VERTEX_OFFSET` entries
  outside a v5 VS, a vertex table window other than the device's;
- scratch (not supported yet), LDS in a v1 blob or above 64 KiB per workgroup (LDS is
  supported since v2: `tests/perf/README/lds.md`), LDS in a graphics stage, more than 1,024 threads
  per workgroup, a target GFX major version other than the device's.

The packer refuses most of these before a blob exists. `tools/asb_pack_test.py` (in
`make -C tests/graphics check`) changes one field of a metadata JSON that packs today and requires a
refusal for that reason. It runs 59 cases over a VS, a PS and two compute blobs. Its controls: the
unchanged bases pack to the same bytes the Makefile builds, an accepted change is reported as not
refused, and a refusal checked against the wrong reason is reported as such. A missing metadata
field is a refusal ("missing field"), not a traceback (found by this test). The `--elf` path is
not covered there (tests/perf's Makefile has its two controls).

### Version 2: compiler-agnostic user SGPRs (Phase 2 step 4)

A v2 blob says what each user SGPR holds; the caller passes one argument block
and never needs to know which compiler made the shader:

```c
struct { uint64_t dst; uint32_t value; } __attribute__((packed)) args = { dst.va, v };
ariel_frame_dispatch(&fr, &cs, &args, sizeof args, groups, 1, 1);
/* hand-written fill (table s0=addr64@0 s2=u32@8): s[0:1] = dst, s2 = value
 * LLVM fill (table s0=psb s4=kernarg): args copied to frame scratch, s[4:5] = its address */
```

`tools/asb_pack.py --elf` packs an LLVM code object directly (kernel descriptor +
metadata note); see `tests/compute/README.md` for what it checks and refuses.

Measured (runs `20261104-144448-phase2`, `20261104-144512-phase2`): 15 targeted
corruptions refused for the right reason; **every** single-bit flip of the code
(224) and of the header (1,024) refused. The blob-loaded fill shader is
byte-identical in the heap to the step 1 shader and runs the same (4 MiB:
28.8 us vs 29.0 us).

### Version 6: a vertex shader on the NGG path (`sdk/PROPOSAL-ngg.md`, 2026-11-05)

A vertex shader is one object and one call (`ariel_vs`, `ariel_cmd_set_vs()`), as a PS5 title sets
its vertex shader; the blob says which hardware stage its code is for:

| | Legacy hardware VS (`.asb` v3..v5) | NGG primitive shader (`.asb` v6) |
|---|---|---|
| Role | the Phase 3 bring-up path, kept for A/B | **the default: the PS5's geometry path** |
| Code address | `SPI_SHADER_PGM_LO / HI_VS` | `SPI_SHADER_PGM_LO / HI_ES` |
| `RSRC1` / `RSRC2`, user data | the VS registers, user entry n = s(n) | the GS registers, user entry n = s(8 + n) |
| Registers the blob carries | none | ten: `VGT_SHADER_STAGES_EN`, `GE_CNTL`, `VGT_GS_ONCHIP_CNTL`, `GE_MAX_OUTPUT_PER_SUBGROUP`, `GE_NGG_SUBGRP_CNTL`, `VGT_GS_INSTANCE_CNT`, `SPI_SHADER_IDX_FORMAT`, `VGT_PRIMITIVEID_EN`, `GE_PC_ALLOC`, `SPI_SHADER_PGM_RSRC4_GS` |
| Extra user entry | none | `NGG_LDS_LAYOUT` (one SGPR, written 0 by `set_vs`) |

The v6 header is the v5 one plus an NGG section at 512 (code at 768). The loader's rules
(`ariel_gfx_desc_check()`, sources in `gfx.h`): the passthrough `VGT_SHADER_STAGES_EN` only;
subgroup sizes consistent with each other, with `GE_MAX_OUTPUT_PER_SUBGROUP` and with `GE_CNTL` (the
GFX10 `VERT_GRP_SIZE` = vertices - 5 workaround), from 26 to 256 vertices; no GS instancing, no
primitive id, no LDS, no reserved bit; `WGP_MODE` is the compiler's bit. Any consistent value loads
(64 is what our compiler emits, 128 is RADV's): a PS5 title brings its own. `RSRC4_GS` and
`GE_PC_ALLOC` depend on the device, so `ariel_vs_init()` compares them with its own computation and
refuses a blob compiled for another device. No call changed: `ariel_cmd_set_vs_args()` and
`ariel_cmd_set_vertex_offset()` pick the user-data registers from the VS object (as do
`ariel_cmd_set_start_instance()` and `ariel_cmd_set_num_instances()`, the instancing calls of
`sdk/PROPOSAL-instancing.md`, `draw.h`). A legacy VS after
an NGG one in the same command buffer needs `ariel_cmd_gfx_default_state()` again (`draw.h`).

The system's preamble (`sdk/PROPOSAL-title-submit.md`): `ariel_cmd_gfx_system_preamble(cb, g,
tf)` writes what every user of the GFX ring writes first and nothing a program could choose
(`CONTEXT_CONTROL`, `CLEAR_STATE`, RADV's GFX10 preamble, the tessellation rings when `tf` is
given, mesa `ac_emit_cp_tess_rings()`), then the title's initial context: 92 context registers
at the values of the default table Ariel's libSceAgc hands out, not measured on a console
(`research/clean-room/agc-defaults.md` section 7, `sdk/src/initial_ctx.h`, generated; title B draws on them
without writing them). The system puts it before a PS5 title's own command buffer;
`ariel_cmd_gfx_default_state()` is the same preamble without the initial context and with the
SDK's fixed-function state for SDK programs, and records the same words as before the split.

## Build

```sh
make -C sdk            # inside ariel-dev (scripts/dev.ps1 or scripts/dev.sh)
make -C tests/core         # builds the SDK first, then the Phase 1 tests
```
